VER_NAME ?= v8.0.0
VER_CODE ?= 80

CORE_SRCS := \
	src/core/log.c \
	src/core/config.c \
	src/detect/device_detect.c \
	src/meta/metamodule.c \
	src/logger/logger_mgr.c \
	src/wakelock/wakelock_opt.c \
	src/custom/customizer.c

DAEMON_SRCS := $(CORE_SRCS) src/main.c
STUB_SRCS   := src/stub/stub_main.c
TEST_SRCS   := $(CORE_SRCS) tests/test_yinzero.c

COMMON_CFLAGS := -std=c11 -D_GNU_SOURCE -Iinclude \
	-Wall -Wextra -Werror -Wpedantic -Wshadow \
	-Wstrict-prototypes -Wmissing-prototypes -Wformat=2 \
	-fno-common -ffile-prefix-map=$(CURDIR)=. -fdebug-prefix-map=$(CURDIR)=.

HOST_CC     ?= cc
HOST_CFLAGS := $(COMMON_CFLAGS) -O2 -g -fsanitize=address,undefined

ANDROID_API ?= 24
ABIS        := arm64-v8a armeabi-v7a x86_64 x86

NDK_TOOLCHAIN := $(ANDROID_NDK_HOME)/toolchains/llvm/prebuilt/linux-x86_64/bin
NDK_CFLAGS    := $(COMMON_CFLAGS) -Os -flto -DNDEBUG -fPIE -ffunction-sections -fdata-sections
NDK_LDFLAGS   := -pie -flto -Wl,--gc-sections -Wl,--build-id=sha1 -s

.PHONY: all test static-check verify-ndk android verify-elf package clean

all: test

test:
	mkdir -p build/host
	$(HOST_CC) $(HOST_CFLAGS) $(TEST_SRCS) -o build/host/test_yinzero
	$(HOST_CC) $(HOST_CFLAGS) $(DAEMON_SRCS) -o build/host/yinzerod
	$(HOST_CC) $(HOST_CFLAGS) $(STUB_SRCS) -o build/host/yinzero-stub
	./build/host/test_yinzero
	./build/host/yinzerod version
	./build/host/yinzero-stub --version

static-check:
	mkdir -p build/static
	clang --analyze -Xanalyzer -analyzer-output=text $(COMMON_CFLAGS) $(DAEMON_SRCS) $(STUB_SRCS)

verify-ndk:
	@test -n "$(ANDROID_NDK_HOME)" || (echo "ANDROID_NDK_HOME is not set" && exit 1)
	@test -d "$(NDK_TOOLCHAIN)" || (echo "NDK toolchain not found at $(NDK_TOOLCHAIN)" && exit 1)
	@echo "[NDK OK] $(ANDROID_NDK_HOME)"

define BUILD_ABI_RULE
build/android/$(1)/yinzerod: $(DAEMON_SRCS)
	mkdir -p build/android/$(1)
	$(NDK_TOOLCHAIN)/$(2)$(ANDROID_API)-clang $(NDK_CFLAGS) $(NDK_LDFLAGS) $(DAEMON_SRCS) -o $$@

build/android/$(1)/yinzero-stub: $(STUB_SRCS)
	mkdir -p build/android/$(1)
	$(NDK_TOOLCHAIN)/$(2)$(ANDROID_API)-clang $(NDK_CFLAGS) $(NDK_LDFLAGS) $(STUB_SRCS) -o $$@
endef

$(eval $(call BUILD_ABI_RULE,arm64-v8a,aarch64-linux-android))
$(eval $(call BUILD_ABI_RULE,armeabi-v7a,armv7a-linux-androideabi))
$(eval $(call BUILD_ABI_RULE,x86_64,x86_64-linux-android))
$(eval $(call BUILD_ABI_RULE,x86,i686-linux-android))

android: verify-ndk \
	build/android/arm64-v8a/yinzerod build/android/arm64-v8a/yinzero-stub \
	build/android/armeabi-v7a/yinzerod build/android/armeabi-v7a/yinzero-stub \
	build/android/x86_64/yinzerod build/android/x86_64/yinzero-stub \
	build/android/x86/yinzerod build/android/x86/yinzero-stub

verify-elf: android
	@for abi in $(ABIS); do \
		for bin in yinzerod yinzero-stub; do \
			f="build/android/$$abi/$$bin"; \
			test -s "$$f" || exit 1; \
			readelf -h "$$f" | grep -q "ELF" || exit 1; \
			echo "[ELF OK] $$f -> $$(readelf -h "$$f" | grep Machine: | xargs)"; \
		done; \
	done

package: verify-elf
	rm -rf build/pkg dist
	mkdir -p build/pkg/META-INF/com/google/android dist
	cp -f META-INF/com/google/android/update-binary build/pkg/META-INF/com/google/android/
	cp -f META-INF/com/google/android/updater-script build/pkg/META-INF/com/google/android/
	cp -f module.prop system.prop customize.sh post-fs-data.sh service.sh action.sh uninstall.sh build/pkg/
	for abi in $(ABIS); do \
		mkdir -p "build/pkg/bin/$$abi"; \
		cp -f "build/android/$$abi/yinzerod" "build/pkg/bin/$$abi/yinzerod"; \
		cp -f "build/android/$$abi/yinzero-stub" "build/pkg/bin/$$abi/yinzero-stub"; \
		chmod 0755 "build/pkg/bin/$$abi/yinzerod" "build/pkg/bin/$$abi/yinzero-stub"; \
	done
	chmod 0755 build/pkg/*.sh
	chmod 0644 build/pkg/module.prop build/pkg/system.prop
	find build/pkg -exec touch -h -t 202601010000.00 {} +
	cd build/pkg && find . -type f | LC_ALL=C sort | zip -X -q ../../dist/YinZero-Universal-$(VER_NAME).zip -@
	cd dist && sha256sum YinZero-Universal-$(VER_NAME).zip > YinZero-Universal-$(VER_NAME).zip.sha256
	@echo "[PACKAGE OK] dist/YinZero-Universal-$(VER_NAME).zip"

clean:
	rm -rf build dist
