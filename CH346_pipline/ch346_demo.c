/*
 * ch346 application demo
 *
 * Copyright (C) 2025 Nanjing Qinheng Microelectronics Co., Ltd.
 * Web:      http://wch.cn
 * Author:   WCH <tech@wch.cn>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Cross-compile with cross-gcc -I /path/to/cross-kernel/include
 *
 * V1.0 - initial version
 *
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <time.h>
#include <endian.h>
#include <linux/hidraw.h>
#include <signal.h>
#include <pthread.h>
#include "ch346_lib.h"

#define MB (1 * 1024 * 1024)
#define FRAME_LEN (32 * 1024)
#define RX_OUTPUT_FILE "ch346_rx.bin"

typedef enum _CH346FUNCTYPE {
	FUNC_FIFO = 0,
	FUNC_SPI,
} CH346FUNCTYPE;

struct ch346 {
	int fd;
	unsigned char version[100];
	CHIP_TYPE chiptype;
	uint32_t dev_id;
	CH346FUNCTYPE functype;
};

static struct ch346 ch346device;
pthread_t sid, rid;
static volatile sig_atomic_t app_running = 1;
static bool read_thread_started = false;
static bool write_thread_started = false;
static bool read_thread_created = false;
static bool write_thread_created = false;

static void *ch346_demo_slave_read(void *arg)
{
	(void)arg;
	bool ret;
	uint8_t oBuffer[SLAVE_MAX_LENGTH];
	uint32_t oLength;
	uint64_t bytes_read = 0;
	uint64_t total_saved = 0;
	struct timeval t1, t2;
	int delta_sec = 0;
	int delta_usec = 0;
	float speed_read = 0.0;
	int MB_Num = 10;
	uint32_t perlen;
	FILE *fp = NULL;

	fp = fopen(RX_OUTPUT_FILE, "ab");
	if (fp == NULL) {
		perror("open rx output file failed");
		return NULL;
	}

	ret = CH346_Slave_Control(ch346device.fd, true);
	if (!ret) {
		fclose(fp);
		return NULL;
	}
	printf("Begin read spi/fifo data from master...\n");
	printf("Saving received data to %s\n", RX_OUTPUT_FILE);

	ret = CH346_Slave_FIFOReset(ch346device.fd);
	if (ret == false) {
		printf("Failed to reset slave fifo.\n");
		fclose(fp);
		return NULL;
	}

	while (app_running) {
		bytes_read = 0;
		gettimeofday(&t1, NULL);
		while (app_running && bytes_read < MB_Num * MB) {
			ret = CH346_Slave_QueryData(ch346device.fd,
						    &oLength);
			if (!ret) {
				printf("CH346_Slave_QueryData failed.\n");
				goto exit;
			}
			if (oLength >= FRAME_LEN) {
				perlen = FRAME_LEN;
				ret = CH346_Slave_ReadData(
					ch346device.fd, oBuffer, &perlen);
				if (!ret) {
					printf("CH346_Slave_ReadData failed.\n");
					goto exit;
				}

				if (fwrite(oBuffer, 1, perlen, fp) != perlen) {
					perror("write rx output file failed");
					goto exit;
				}
				fflush(fp);

				bytes_read += perlen;
				total_saved += perlen;
			} else {
				usleep(100);
				continue;
			}
		}

		if (!app_running)
			break;

		gettimeofday(&t2, NULL);

		delta_sec = t2.tv_sec - t1.tv_sec;
		delta_usec = t2.tv_usec - t1.tv_usec;

		if (delta_usec < 0) {
			delta_sec--;
			delta_usec = 1000000 + delta_usec;
		}
		speed_read =
			(float)(MB_Num) /
			(float)(delta_sec + (float)delta_usec / 1000000);

		printf("RX %d MB takes: %2d sec %2d us, up speed: %4.2f MB/s\n",
		       MB_Num, delta_sec, delta_usec, speed_read);
	}

exit:
	ret = CH346_Slave_Control(ch346device.fd, false);
	if (!ret)
		printf("CH346_Slave_Control disable error.\n");
	if (fp != NULL)
		fclose(fp);

	printf("Saved total %llu bytes to %s\n",
	       (unsigned long long)total_saved, RX_OUTPUT_FILE);

	read_thread_started = false;
	return NULL;
}

static void *ch346_demo_slave_write(void *arg)
{
	(void)arg;
	bool ret = false;
	uint8_t iBuffer[SLAVE_MAX_LENGTH];
	uint64_t bytes_write = 0;
	struct timeval t1, t2;
	int delta_sec = 0;
	int delta_usec = 0;
	float speed_write = 0.0;
	int MB_Num = 10;
	int i;
	uint32_t perlen;

	sleep(2);

	printf("Begin write spi/fifo to from master...\n");

	for (i = 0; i < SLAVE_MAX_LENGTH; i++)
		iBuffer[i] = i;

	while (app_running) {
		bytes_write = 0;
		gettimeofday(&t1, NULL);
		while (app_running && bytes_write < MB_Num * MB) {
			perlen = 8192;
			ret = CH346_Slave_WriteData(
				ch346device.fd, iBuffer + bytes_write % MB,
				&perlen);
			if (!ret || perlen != 8192) {
				printf("CH346_Slave_WriteData failed.\n");
				break;
			}
			bytes_write += 8192;
		}
		gettimeofday(&t2, NULL);

		delta_sec = t2.tv_sec - t1.tv_sec;
		delta_usec = t2.tv_usec - t1.tv_usec;

		if (delta_usec < 0) {
			delta_sec--;
			delta_usec = 1000000 + delta_usec;
		}
		speed_write =
			(float)(MB_Num) /
			(float)(delta_sec + (float)delta_usec / 1000000);

		printf("TX %d MB takes: %2d sec %2d us, up speed: %4.2f MB/s\n",
		       MB_Num, delta_sec, delta_usec, speed_write);
	}

	write_thread_started = false;
	return NULL;
}

bool Show_DevMsg(char *pathname)
{
	int ret;
	uint16_t vendor, product;
	uint8_t mode;

	if (strstr(pathname, "ch34x_pis")) {
		/* Get Driver Version */
		ret = CH34x_GetDriverVersion(ch346device.fd,
					     ch346device.version);
		if (ret == false) {
			printf("CH34x_GetDriverVersion error.\n");
			goto exit;
		}
		printf("Driver version: %s\n", ch346device.version);

		/* Get Chip Type */
		ret = CH34x_GetChipType(ch346device.fd,
					&ch346device.chiptype);
		if (ret == false) {
			printf("CH34x_GetChipType error.\n");
			goto exit;
		}
		if (ch346device.chiptype != CHIP_CH346C) {
			printf("Current chip operating is CH341/CH347, please use other demos.\n");
			goto exit;
		}

		/* Get Device ID */
		ret = CH34X_GetDeviceID(ch346device.fd,
					&ch346device.dev_id);
		if (ret == false) {
			printf("CH34X_GetDeviceID error.\n");
			goto exit;
		}
		vendor = ch346device.dev_id;
		product = ch346device.dev_id >> 16;
		printf("Vendor ID: 0x%4x, Product ID: 0x%4x\n", vendor,
		       product);

		/* Get Device Mode */
		ret = CH346_GetMode(ch346device.fd, &mode);
		if (ret == false) {
			printf("CH346_GetMode error.\n");
			goto exit;
		}

		if (mode == 0x00) {
			ch346device.functype = FUNC_FIFO;
			printf("Device operating has function [FIFO].\n");
		} else {
			ch346device.functype = FUNC_SPI;
			printf("Device operating has function [SPI].\n");
		}
	}
	return true;

exit:
	return false;
}

static void sig_handler(int signo)
{
	int ret;

	printf("capture sign no:%d\n", signo);
	app_running = 0;
	if (ch346device.fd) {
		ret = CH346_Slave_Control(ch346device.fd, false);
		if (!ret)
			printf("CH346_Slave_Control disable error.\n");
	}
}

static bool start_read_thread(void)
{
	int ret;

	if (read_thread_started) {
		printf("Read thread is already running.\n");
		return true;
	}

	ret = pthread_create(&rid, NULL, ch346_demo_slave_read, NULL);
	if (ret != 0) {
		printf("pthread-read create error.\n");
		return false;
	}

	read_thread_started = true;
	read_thread_created = true;
	return true;
}

static bool start_write_thread(void)
{
	int ret;

	if (write_thread_started) {
		printf("Write thread is already running.\n");
		return true;
	}

	ret = pthread_create(&sid, NULL, ch346_demo_slave_write, NULL);
	if (ret != 0) {
		printf("pthread-write create error.\n");
		return false;
	}

	write_thread_started = true;
	write_thread_created = true;
	return true;
}

int main(int argc, char *argv[])
{
	bool ret;
	char choice, ch;

	if (argc != 2) {
		printf("Usage: sudo %s [device]\n", argv[0]);
		return -1;
	}

	/* open device */
	ch346device.fd = CH346OpenDevice(argv[1]);
	if (ch346device.fd < 0) {
		printf("CH346OpenDevice false.\n");
		return -1;
	}
	printf("Open device %s succeed, fd: %d\n", argv[1],
	       ch346device.fd);

	signal(SIGINT, sig_handler);

	ret = Show_DevMsg(argv[1]);
	if (ret == false)
		return -1;

	sleep(1);

	ret = CH346_SlaveInit(ch346device.fd);
	if (ret == false)
		return -1;

	if (strstr(argv[1], "ch34x_pis")) {
		ret = CH34xSetTimeout(ch346device.fd, 2000, 2000);
		if (ret == false) {
			printf("CH34xSetTimeout false.\n");
			return -1;
		}
	}

	while (1) {
		printf("\npress r to read spi/fifo data from master,\n"
		       "w to write spi/fifo data to master,\n"
		       "b to start both read/write threads, q to quit.\n");

		scanf("%c", &choice);
		while ((ch = getchar()) != EOF && ch != '\n')
			;
		if (choice == 'q')
			break;

		switch (choice) {
		case 'w':
			ret = start_write_thread();
			if (ret == false)
				goto exit;
			break;
		case 'r':
			ret = start_read_thread();
			if (ret == false)
				goto exit;
			break;
		case 'b':
			ret = start_write_thread();
			if (ret == false)
				goto exit;
			ret = start_read_thread();
			if (ret == false)
				goto exit;
			break;
		default:
			printf("Bad choice, please input again.\n");
			break;
		}
	}

	app_running = 0;

	if (write_thread_created)
		pthread_join(sid, NULL);
	if (read_thread_created)
		pthread_join(rid, NULL);

	/* close the device */
	if (CH346CloseDevice(ch346device.fd)) {
		printf("Close device succeed.\n");
	}

exit:
	return 0;
}
