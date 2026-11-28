# 服务器 Makefile
# 用法：在 te_media_server 目录下执行 make，产物就是 ./main
# 等价于手动：gcc $(find src -name '*.c') -pthread -lcurl -lm -o main

CC      = gcc
# cJSON.c 是第三方代码，缩进写法会触发 misleading-indentation 警告，直接关掉这条
CFLAGS  = -Wall -O2 -pthread -Wno-misleading-indentation
LDLIBS  = -lcurl -lm
TARGET  = main
SRCS    = $(shell find src -name '*.c')

$(TARGET): $(SRCS)
	$(CC) $(SRCS) $(CFLAGS) $(LDLIBS) -o $(TARGET)

clean:
	rm -f $(TARGET)

.PHONY: clean
