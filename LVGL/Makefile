#
# Makefile
#
CC = aarch64-linux-gcc

LVGL_DIR_NAME ?= lvgl
LVGL_DIR ?= ${shell pwd}
CFLAGS ?= -O3 -g0 -I$(LVGL_DIR)/ -I$(LVGL_DIR)/my/inc -I$(LVGL_DIR)/ui -Wall -Wshadow -Wundef -Wmissing-prototypes -Wno-discarded-qualifiers -Wall -Wextra -Wno-unused-function -Wno-error=strict-prototypes -Wpointer-arith -fno-strict-aliasing -Wno-error=cpp -Wuninitialized -Wmaybe-uninitialized -Wno-unused-parameter -Wno-missing-field-initializers -Wtype-limits -Wsizeof-pointer-memaccess -Wno-format-nonliteral -Wno-cast-qual -Wunreachable-code -Wno-switch-default -Wreturn-type -Wmultichar -Wformat-security -Wno-ignored-qualifiers -Wno-error=pedantic -Wno-sign-compare -Wno-error=missing-prototypes -Wdouble-promotion -Wclobbered -Wdeprecated -Wempty-body -Wtype-limits -Wshift-negative-value -Wstack-usage=2048 -Wno-unused-value -Wno-unused-parameter -Wno-missing-field-initializers -Wuninitialized -Wmaybe-uninitialized -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wtype-limits -Wsizeof-pointer-memaccess -Wno-format-nonliteral -Wpointer-arith -Wno-cast-qual -Wmissing-prototypes -Wunreachable-code -Wno-switch-default -Wreturn-type -Wmultichar -Wno-discarded-qualifiers -Wformat-security -Wno-ignored-qualifiers -Wno-sign-compare
SYSROOT ?= /usr/local/aarch64/aarch64-rk3568-linux-gnu/aarch64-buildroot-linux-gnu/sysroot
LDFLAGS ?= -Wl,--no-as-needed -Wl,-rpath-link,$(SYSROOT)/usr/lib -lavformat -lavcodec -lswscale -lavutil -lpthread -lm -lavformat
BIN = demo


#Collect the files to compile
MAINSRC = ./main.c

include $(LVGL_DIR)/lvgl/lvgl.mk
include $(LVGL_DIR)/lv_drivers/lv_drivers.mk

CSRCS +=$(LVGL_DIR)/mouse_cursor_icon.c 
CSRCS +=$(wildcard $(LVGL_DIR)/my/src/*.c)
# CSRCS +=$(LVGL_DIR)/my/src/test_img.c
# 注意：lvgl/src 的源文件由 lvgl.mk / extra.mk 等子 mk 负责收集，这里不要再 find 一次
# 否则同一个 lv_ffmpeg.c 会被加入两遍，链接时出现 multiple definition
CSRCS  += $(shell find $(LVGL_DIR)/ui -name '*.c')
CFLAGS += -I/mnt/hgfs/9_29/LVGL
CFLAGS += -I/mnt/hgfs/9_29/LVGL/lvgl
CFLAGS += -I/mnt/hgfs/9_29/LVGL/ui
CFLAGS += -DLV_CONF_INCLUDE_SIMPLE



OBJEXT ?= .o

AOBJS = $(ASRCS:.S=$(OBJEXT))
COBJS = $(CSRCS:.c=$(OBJEXT))

MAINOBJ = $(MAINSRC:.c=$(OBJEXT))

SRCS = $(ASRCS) $(CSRCS) $(MAINSRC)
OBJS = $(AOBJS) $(COBJS)

## MAINOBJ -> OBJFILES

all: default

%.o: %.c
	@$(CC)  $(CFLAGS) -c $< -o $@
	@echo "CC $<"
    
default: $(AOBJS) $(COBJS) $(MAINOBJ)
	$(CC) -o $(BIN) $(MAINOBJ) $(AOBJS) $(COBJS) $(LDFLAGS)

clean: 
	rm -f $(BIN) $(AOBJS) $(COBJS) $(MAINOBJ)

