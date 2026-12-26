# make modules KDIR=<noyau patché Xenomai> [ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf-]
# make app     XENO_CONFIG=<...>/xeno-config
# make test    (simulation sur PC, sans Xenomai ni Raspberry Pi)
ifneq ($(KERNELRELEASE),)

obj-m += src/drivers/radar_sonar.o
obj-m += src/drivers/radar_buzzer.o

else

KDIR        ?= /lib/modules/$(shell uname -r)/build
XENO_CONFIG ?= /usr/xenomai/bin/xeno-config
BUILD       := build

all: modules app

modules:
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules

app:
	mkdir -p $(BUILD)
	$$($(XENO_CONFIG) --cc) src/app/radar_app.c -o $(BUILD)/radar_app \
		-Wall -Wextra $$($(XENO_CONFIG) --posix --cflags) $$($(XENO_CONFIG) --posix --ldflags)

test:
	mkdir -p $(BUILD)
	for t in logic sonar buzzer; do \
		$(CC) -std=gnu11 -Wall -Isim/include sim/test_$$t.c -o $(BUILD)/test_$$t && ./$(BUILD)/test_$$t || exit 1; \
	done
	$(CC) -Wall -Wextra src/app/radar_app.c -o $(BUILD)/radar_app_host -lpthread -lrt

clean:
	rm -rf $(BUILD)
	-$(MAKE) -C $(KDIR) M=$(CURDIR) clean

.PHONY: all modules app test clean
endif
