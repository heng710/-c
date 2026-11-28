#
# LVGL 8.2 多媒体娱乐屏幕 UI（RK3568 / framebuffer）
#   make        编译出 demo
#   make clean  清掉 demo 和所有 .o
#

CC = aarch64-linux-gcc

LVGL_DIR_NAME ?= lvgl
LVGL_DIR     ?= ${shell pwd}

# 只留真正需要的告警开关，原来那串重复的 CFLAGS 已删
CFLAGS ?= -O3 -g0 -I$(LVGL_DIR) -I$(LVGL_DIR)/ui -Wall -Wextra \
          -Wno-unused-parameter -Wno-missing-field-initializers \
          -Wno-unused-function -Wno-sign-compare -fno-strict-aliasing

SYSROOT  ?= /usr/local/aarch64/aarch64-rk3568-linux-gnu/aarch64-buildroot-linux-gnu/sysroot
LDFLAGS  ?= -Wl,--no-as-needed -Wl,-rpath-link,$(SYSROOT)/usr/lib -lpthread -lm

BIN = demo

MAINSRC = ./main.c

include $(LVGL_DIR)/lvgl/lvgl.mk
include $(LVGL_DIR)/lv_drivers/lv_drivers.mk

CSRCS += $(LVGL_DIR)/mouse_cursor_icon.c
CSRCS += $(wildcard $(LVGL_DIR)/my/src/*.c)
# ui 下的 .c 全部自动收（新增页面不用改 Makefile）。
# lvgl/src 的源文件已由 lvgl.mk 收好，这里不要再 find 一次，否则重复定义。
CSRCS += $(shell find $(LVGL_DIR)/ui -name '*.c')

CFLAGS += -DLV_CONF_INCLUDE_SIMPLE

OBJEXT ?= .o

AOBJS    = $(ASRCS:.S=$(OBJEXT))
COBJS    = $(CSRCS:.c=$(OBJEXT))
MAINOBJ  = $(MAINSRC:.c=$(OBJEXT))

SRCS = $(ASRCS) $(CSRCS) $(MAINSRC)
OBJS = $(AOBJS) $(COBJS)

all: default

%.o: %.c
	@$(CC) $(CFLAGS) -c $< -o $@
	@echo "CC $<"

default: $(AOBJS) $(COBJS) $(MAINOBJ)
	$(CC) -o $(BIN) $(MAINOBJ) $(AOBJS) $(COBJS) $(LDFLAGS)

clean:
	rm -f $(BIN) $(AOBJS) $(COBJS) $(MAINOBJ)
	find . -name '*.o' -delete
