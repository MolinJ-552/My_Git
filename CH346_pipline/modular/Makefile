CC ?= gcc
CFLAGS ?= -O2 -Wall -Wextra -std=c11 -I$(HOME)/CH346/dynamic
LDFLAGS ?= -L$(HOME)/CH346/dynamic -lch347 -lm -lpthread

TARGET = ch346_pipeline
PC_TARGET = cwru_pipeline
SOURCES = \
	app_main.c \
	app_config.c \
	input_source.c \
	input_ch346.c \
	input_file.c \
	input_cwru.c \
	ch346_chunk_parser.c \
	frame_parser.c \
	ring_buffer.c \
	preprocess.c \
	features.c \
	diagnosis.c \
	output.c

PC_SOURCES = \
	app_main.c \
	app_config.c \
	input_source.c \
	input_ch346_stub.c \
	input_file.c \
	input_cwru.c \
	ch346_chunk_parser.c \
	frame_parser.c \
	ring_buffer.c \
	preprocess.c \
	features.c \
	diagnosis.c \
	output.c

OBJECTS = $(SOURCES:.c=.o)
PC_OBJECTS = $(PC_SOURCES:.c=.o)

all: $(TARGET)

pc: $(PC_TARGET)

$(TARGET): $(OBJECTS)
	$(CC) $(CFLAGS) -o $@ $(OBJECTS) $(LDFLAGS)

$(PC_TARGET): $(PC_OBJECTS)
	$(CC) $(CFLAGS) -o $@ $(PC_OBJECTS) -lm -lpthread

clean:
	rm -f $(TARGET) $(PC_TARGET) $(OBJECTS) $(PC_OBJECTS)
