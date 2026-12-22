# APEX TransLayer - OpenOrbis PS4 package build
TITLE       := APEX TransLayer
VERSION     := 0.7.26
TITLE_ID    := APTL00001
CONTENT_ID  := IV0000-APTL00001_00-APEXTRANS0000000
RUNTIME_MODULE_DIR ?= $(TOOLCHAIN)/bin/data/modules

TOOLCHAIN   := $(OO_PS4_TOOLCHAIN)
PLATFORM    ?= linux
BINDIR      := $(TOOLCHAIN)/bin/$(PLATFORM)
INTDIR      := build
ZLIB_SOURCE_DIR ?= $(INTDIR)/zlib-source/zlib_partial
ZLIB_PARTIAL_SOURCES := $(notdir $(wildcard $(ZLIB_SOURCE_DIR)/source/*.c))
ZLIB_PS4_DIR := $(INTDIR)/zlib-ps4
ZLIB_PS4_OBJECTS := $(addprefix $(ZLIB_PS4_DIR)/,$(ZLIB_PARTIAL_SOURCES:.c=.o))
ZLIB_PS4_OBJECT := $(ZLIB_PS4_DIR)/zlib_combined.o
CFILES      := $(wildcard src/*.c)
OBJS        := $(patsubst src/%.c,$(INTDIR)/%.o,$(CFILES))

CFLAGS      := -x c++ -std=c++11 -D_BSD_SOURCE=1 -D__BSD_VISIBLE=1 --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -c -Iinclude -Igraphics/opengnm/include -Igraphics/Vulkan-Headers/include -isysroot $(TOOLCHAIN) -isystem $(TOOLCHAIN)/include -I$(ZLIB_SOURCE_DIR)/include -O2 -Wall -Wextra -MMD -MP
LDFLAGS     := -m elf_x86_64 -pie --script $(TOOLCHAIN)/link.x --eh-frame-hdr -L$(TOOLCHAIN)/lib -lc -lkernel -lSceVideoOut -lScePad -lSceUserService -lSceSystemService -Lgraphics/opengnm -lopengnm -lSceGnmDriver $(TOOLCHAIN)/lib/crt1.o

# Optional ps4-kit RADV + VideoOut WSI backend. Build its toolchain and Mesa
# archives with tools/build_ps4kit_backend.sh, then set PS4_KIT_MESA=1.
PS4_KIT_DIR  ?= upstream/ps4-kit
PS4_KIT_BUILD ?= $(HOME)/ps4kit-build
PS4_SYSROOT  ?= $(PS4_KIT_BUILD)/sysroot
PS4_MESA_BUILD ?= $(PS4_KIT_BUILD)/build/mesa
PS4_MESA_SRC ?= $(PS4_KIT_BUILD)/src/mesa
PS4_KIT_CXX  ?= clang++-21
PS4_KIT_MESA ?= 0
PS4_KIT_MESA_ARCHIVES := $(addprefix $(PS4_MESA_BUILD)/,src/amd/vulkan/libvulkan_radeon.a src/amd/common/libamd_common.a src/amd/compiler/libaco.a src/amd/addrlib/libaddrlib.a src/vulkan/util/libvulkan_util.a src/compiler/spirv/libvtn.a src/compiler/nir/libnir.a src/compiler/libcompiler.a src/util/libxmlconfig.a src/util/libmesa_util.a src/util/libmesa_util_simd.a src/util/libmesa_util_clflush.a src/util/libmesa_util_clflushopt.a src/util/libparson.a src/util/blake3/libblake3.a src/c11/impl/libmesa_util_c11.a)
PS4_KIT_WSI_OBJECT := $(INTDIR)/ps4_vk_wsi.o
PS4_KIT_OBJECTS :=
PS4_KIT_LINK_FLAGS :=
ifeq ($(PS4_KIT_MESA),1)
PS4_KIT_OBJECTS += $(PS4_KIT_WSI_OBJECT)
PS4_KIT_LINK_FLAGS += -L$(PS4_SYSROOT)/lib --whole-archive $(PS4_KIT_MESA_ARCHIVES) --no-whole-archive -lc++ -lc++abi -lunwind -lz -lSceSystemService
endif

HOST_CC     ?= cc
HOST_CFLAGS := -D_DEFAULT_SOURCE=1 -std=c11 -O2 -Wall -Wextra -Werror -pedantic -Iinclude -Igraphics/Vulkan-Headers/include
HOST_TRANSLATE_TEST := $(INTDIR)/a64_translate_tests
HOST_JIT_TEST       := $(INTDIR)/a64_jit_tests
HOST_ELF_TEST       := $(INTDIR)/android_elf_tests
HOST_CONTROL_TEST   := $(INTDIR)/apex_controls_tests
HOST_PACKAGE_TEST   := $(INTDIR)/android_package_tests
HOST_PACKAGE_MANIFEST_TEST := $(INTDIR)/android_package_manifest_tests
HOST_DEX_VM_TEST := $(INTDIR)/android_dex_vm_tests
HOST_ART_HEAP_TEST := $(INTDIR)/android_art_heap_tests
HOST_JNI_TEST       := $(INTDIR)/android_jni_tests
HOST_RUNTIME_TEST   := $(INTDIR)/android_runtime_tests
HOST_MANIFEST_TEST  := $(INTDIR)/android_manifest_tests
HOST_PROPERTIES_TEST := $(INTDIR)/android_properties_tests
HOST_LOG_TEST        := $(INTDIR)/android_log_tests
HOST_ASSETS_TEST     := $(INTDIR)/android_assets_tests
HOST_AASSET_TEST     := $(INTDIR)/android_aasset_compat_tests
HOST_AASSET_ZIP_TEST := $(INTDIR)/android_aasset_zip_tests
HOST_PROPERTY_COMPAT_TEST := $(INTDIR)/bionic_properties_compat_tests
HOST_BIONIC_LOG_TEST := $(INTDIR)/bionic_log_compat_tests
HOST_ZIP_TEST := $(INTDIR)/android_zip_tests
HOST_LINKER_TEST := $(INTDIR)/android_linker_tests
HOST_NATIVE_LIB_TEST := $(INTDIR)/android_native_libs_tests
HOST_NATIVE_DEPS_TEST := $(INTDIR)/android_native_deps_tests
HOST_NATIVE_LOADER_TEST := $(INTDIR)/android_native_loader_tests
HOST_GUEST_MEMORY_TEST := $(INTDIR)/guest_memory_tests
HOST_GUEST_CPU_TEST := $(INTDIR)/guest_cpu_tests
HOST_VULKAN_BRIDGE_TEST := $(INTDIR)/android_vulkan_bridge_tests

.PHONY: all clean pkg test
.DELETE_ON_ERROR:
-include $(OBJS:.o=.d)

.DEFAULT_GOAL := all
all: $(CONTENT_ID).pkg

$(INTDIR):
	mkdir -p $(INTDIR)

$(INTDIR)/%.o: src/%.c Makefile include/a64_translate.h include/a64_jit.h include/android_elf.h include/apex_controls.h include/android_jni.h include/android_runtime.h include/android_boot.h include/android_dex.h include/android_dex_vm.h include/android_art.h include/android_art_heap.h include/android_manifest.h include/android_properties.h include/android_log.h include/android_assets.h include/android_aasset_compat.h include/bionic_properties_compat.h include/bionic_log_compat.h include/android_zip.h include/android_native_libs.h include/android_native_deps.h include/android_native_loader.h include/guest_memory.h include/guest_cpu.h include/android_vulkan_bridge.h include/graphics_gnm.h include/apex_apk_icon.h $(ZLIB_SOURCE_DIR)/include/zlib.h | $(INTDIR)
	clang $(CFLAGS) -o $@ $<

$(HOST_TRANSLATE_TEST): src/a64_translate.c tests/test_a64_translate.c include/a64_translate.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/a64_translate.c tests/test_a64_translate.c -o $@

$(HOST_JIT_TEST): src/a64_translate.c src/a64_jit.c src/a64_jit_memory.c tests/test_a64_jit.c include/a64_translate.h include/a64_jit.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/a64_translate.c src/a64_jit.c src/a64_jit_memory.c tests/test_a64_jit.c -o $@

$(HOST_ELF_TEST): src/android_elf.c tests/test_android_elf.c include/android_elf.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_elf.c tests/test_android_elf.c -o $@

$(HOST_CONTROL_TEST): src/apex_controls.c tests/test_apex_controls.c include/apex_controls.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/apex_controls.c tests/test_apex_controls.c -o $@

$(HOST_PACKAGE_TEST): src/android_package.c src/android_zip.c tests/test_android_package.c include/android_package.h include/android_zip.h include/android_manifest.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_package.c src/android_zip.c src/android_manifest.c tests/test_android_package.c -lz -o $@

$(HOST_PACKAGE_MANIFEST_TEST): src/android_package.c src/android_zip.c src/android_manifest.c src/android_dex.c src/android_boot.c src/android_runtime.c src/android_jni.c src/apex_controls.c tests/test_android_package_manifest.c include/android_package.h include/android_zip.h include/android_manifest.h include/android_dex.h include/android_boot.h include/android_runtime.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_package.c src/android_zip.c src/android_manifest.c src/android_dex.c src/android_boot.c src/android_runtime.c src/android_jni.c src/apex_controls.c tests/test_android_package_manifest.c -lz -o $@

$(HOST_DEX_VM_TEST): src/android_art.c src/android_art_heap.c src/android_dex_vm.c src/android_dex_method.c src/android_dex_image.c src/android_dex.c src/android_zip.c tests/test_android_dex_vm.c include/android_art.h include/android_art_heap.h include/android_dex_vm.h include/android_dex.h include/android_zip.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_art.c src/android_art_heap.c src/android_dex_vm.c src/android_dex_method.c src/android_dex_image.c src/android_dex.c src/android_zip.c tests/test_android_dex_vm.c -lz -o $@

$(HOST_ART_HEAP_TEST): src/android_art_heap.c tests/test_android_art_heap.c include/android_art_heap.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_art_heap.c tests/test_android_art_heap.c -o $@

$(HOST_JNI_TEST): src/android_jni.c tests/test_android_jni.c include/android_jni.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_jni.c tests/test_android_jni.c -o $@

$(HOST_RUNTIME_TEST): src/android_runtime.c src/android_jni.c src/android_manifest.c src/apex_controls.c tests/test_android_runtime.c include/android_runtime.h include/android_jni.h include/android_manifest.h include/apex_controls.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_runtime.c src/android_jni.c src/android_manifest.c src/apex_controls.c tests/test_android_runtime.c -o $@

$(HOST_MANIFEST_TEST): src/android_manifest.c src/android_runtime.c src/android_jni.c src/apex_controls.c tests/test_android_manifest.c include/android_manifest.h include/android_runtime.h include/android_jni.h include/apex_controls.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_manifest.c src/android_runtime.c src/android_jni.c src/apex_controls.c tests/test_android_manifest.c -o $@

$(HOST_PROPERTIES_TEST): src/android_properties.c tests/test_android_properties.c include/android_properties.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_properties.c tests/test_android_properties.c -o $@

$(HOST_LOG_TEST): src/android_log.c tests/test_android_log.c include/android_log.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_log.c tests/test_android_log.c -o $@

$(HOST_ASSETS_TEST): src/android_assets.c src/android_zip.c tests/test_android_assets.c include/android_assets.h include/android_zip.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_assets.c src/android_zip.c tests/test_android_assets.c -lz -o $@

$(HOST_AASSET_TEST): src/android_aasset_compat.c src/android_assets.c src/android_zip.c tests/test_android_aasset_compat.c include/android_aasset_compat.h include/android_assets.h include/android_zip.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_aasset_compat.c src/android_assets.c src/android_zip.c tests/test_android_aasset_compat.c -lz -o $@

$(HOST_AASSET_ZIP_TEST): src/android_aasset_compat.c src/android_assets.c src/android_zip.c tests/test_android_aasset_zip.c include/android_aasset_compat.h include/android_assets.h include/android_zip.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_aasset_compat.c src/android_assets.c src/android_zip.c tests/test_android_aasset_zip.c -lz -o $@

$(HOST_PROPERTY_COMPAT_TEST): src/bionic_properties_compat.c src/android_properties.c tests/test_bionic_properties_compat.c include/bionic_properties_compat.h include/android_properties.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/bionic_properties_compat.c src/android_properties.c tests/test_bionic_properties_compat.c -o $@

$(HOST_BIONIC_LOG_TEST): src/bionic_log_compat.c src/android_log.c tests/test_bionic_log_compat.c include/bionic_log_compat.h include/android_log.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/bionic_log_compat.c src/android_log.c tests/test_bionic_log_compat.c -o $@

$(HOST_LINKER_TEST): src/android_linker.c src/android_elf.c tests/test_android_linker.c include/android_linker.h include/android_elf.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_linker.c src/android_elf.c tests/test_android_linker.c -o $@

$(HOST_ZIP_TEST): src/android_zip.c tests/test_android_zip.c include/android_zip.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_zip.c tests/test_android_zip.c -lz -o $@

$(HOST_NATIVE_LIB_TEST): src/android_native_libs.c src/android_zip.c tests/test_android_native_libs.c include/android_native_libs.h include/android_zip.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_native_libs.c src/android_zip.c tests/test_android_native_libs.c -lz -o $@

$(HOST_NATIVE_DEPS_TEST): src/android_native_deps.c src/android_linker.c src/android_elf.c tests/test_android_native_deps.c include/android_native_deps.h include/android_linker.h include/android_elf.h include/android_native_libs.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_native_deps.c src/android_linker.c src/android_elf.c tests/test_android_native_deps.c -o $@

$(HOST_NATIVE_LOADER_TEST): src/android_native_loader.c src/android_native_deps.c src/android_linker.c src/android_elf.c src/guest_memory.c src/guest_cpu.c src/a64_translate.c src/a64_jit.c src/a64_jit_memory.c tests/test_android_native_loader.c include/android_native_loader.h include/android_native_deps.h include/android_linker.h include/android_elf.h include/guest_memory.h include/guest_cpu.h include/a64_translate.h include/a64_jit.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_native_loader.c src/android_native_deps.c src/android_linker.c src/android_elf.c src/guest_memory.c src/guest_cpu.c src/a64_translate.c src/a64_jit.c src/a64_jit_memory.c tests/test_android_native_loader.c -o $@

$(HOST_GUEST_MEMORY_TEST): src/guest_memory.c src/a64_translate.c src/a64_jit.c src/a64_jit_memory.c tests/test_guest_memory.c include/guest_memory.h include/a64_translate.h include/a64_jit.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/guest_memory.c src/a64_translate.c src/a64_jit.c src/a64_jit_memory.c tests/test_guest_memory.c -o $@

$(HOST_GUEST_CPU_TEST): src/guest_cpu.c src/guest_memory.c src/a64_translate.c src/a64_jit.c src/a64_jit_memory.c tests/test_guest_cpu.c include/guest_cpu.h include/guest_memory.h include/a64_translate.h include/a64_jit.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/guest_cpu.c src/guest_memory.c src/a64_translate.c src/a64_jit.c src/a64_jit_memory.c tests/test_guest_cpu.c -o $@

$(HOST_VULKAN_BRIDGE_TEST): src/android_vulkan_bridge.c src/android_linker.c src/android_elf.c src/guest_cpu.c src/guest_memory.c src/a64_translate.c src/a64_jit.c src/a64_jit_memory.c tests/test_android_vulkan_bridge.c include/android_vulkan_bridge.h include/android_linker.h include/guest_cpu.h include/guest_memory.h include/a64_translate.h include/a64_jit.h | $(INTDIR)
	$(HOST_CC) $(HOST_CFLAGS) src/android_vulkan_bridge.c src/android_linker.c src/android_elf.c src/guest_cpu.c src/guest_memory.c src/a64_translate.c src/a64_jit.c src/a64_jit_memory.c tests/test_android_vulkan_bridge.c -o $@

test: $(HOST_TRANSLATE_TEST) $(HOST_JIT_TEST) $(HOST_ELF_TEST) $(HOST_CONTROL_TEST) $(HOST_PACKAGE_TEST) $(HOST_PACKAGE_MANIFEST_TEST) $(HOST_DEX_VM_TEST) $(HOST_ART_HEAP_TEST) $(HOST_JNI_TEST) $(HOST_RUNTIME_TEST) $(HOST_MANIFEST_TEST) $(HOST_PROPERTIES_TEST) $(HOST_LOG_TEST) $(HOST_ASSETS_TEST) $(HOST_AASSET_TEST) $(HOST_AASSET_ZIP_TEST) $(HOST_PROPERTY_COMPAT_TEST) $(HOST_BIONIC_LOG_TEST) $(HOST_ZIP_TEST) $(HOST_LINKER_TEST) $(HOST_NATIVE_LIB_TEST) $(HOST_NATIVE_DEPS_TEST) $(HOST_NATIVE_LOADER_TEST) $(HOST_GUEST_MEMORY_TEST) $(HOST_GUEST_CPU_TEST) $(HOST_VULKAN_BRIDGE_TEST)
	./$(HOST_TRANSLATE_TEST)
	./$(HOST_JIT_TEST)
	./$(HOST_ELF_TEST)
	./$(HOST_CONTROL_TEST)
	./$(HOST_PACKAGE_TEST)
	./$(HOST_PACKAGE_MANIFEST_TEST)
	./$(HOST_DEX_VM_TEST)
	./$(HOST_ART_HEAP_TEST)
	./$(HOST_JNI_TEST)
	./$(HOST_RUNTIME_TEST)
	./$(HOST_MANIFEST_TEST)
	./$(HOST_PROPERTIES_TEST)
	./$(HOST_LOG_TEST)
	./$(HOST_ASSETS_TEST)
	./$(HOST_AASSET_TEST)
	./$(HOST_AASSET_ZIP_TEST)
	./$(HOST_PROPERTY_COMPAT_TEST)
	./$(HOST_BIONIC_LOG_TEST)
	./$(HOST_ZIP_TEST)
	./$(HOST_LINKER_TEST)
	./$(HOST_NATIVE_LIB_TEST)
	./$(HOST_NATIVE_DEPS_TEST)
	./$(HOST_NATIVE_LOADER_TEST)
	./$(HOST_GUEST_MEMORY_TEST)
	./$(HOST_GUEST_CPU_TEST)
	./$(HOST_VULKAN_BRIDGE_TEST)

$(ZLIB_PS4_DIR):
	mkdir -p $@

$(ZLIB_PS4_DIR)/%.o: $(ZLIB_SOURCE_DIR)/source/%.c | $(ZLIB_PS4_DIR)
	clang -x c -std=c11 -D__BSD_VISIBLE=1 --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -c -I$(ZLIB_SOURCE_DIR)/include -isysroot $(TOOLCHAIN) -isystem $(TOOLCHAIN)/include -O2 -Wall -Wextra -o $@ $<

$(ZLIB_PS4_OBJECT): $(ZLIB_PS4_OBJECTS)
	ld.lld -r -o $@ $^

$(PS4_KIT_WSI_OBJECT): $(PS4_KIT_DIR)/gpu/ps4_vk_wsi.cpp $(PS4_KIT_DIR)/gpu/ps4_vk_wsi.h | $(INTDIR)
	@test -s "$(PS4_MESA_BUILD)/src/amd/vulkan/libvulkan_radeon.a" || { echo "Missing ps4-kit RADV archives; run tools/build_ps4kit_backend.sh" >&2; exit 1; }
	$(PS4_KIT_CXX) -target x86_64-pc-freebsd12-elf -D_GNU_SOURCE -D__PS4__ -D__OPENORBIS__ -D__ORBIS__ -DPS4 -D__BSD_VISIBLE -D_BSD_SOURCE -fPIC -funwind-tables -march=btver2 -nostdinc++ -isystem $(PS4_SYSROOT)/include/c++/v1 -isysroot $(TOOLCHAIN) -isystem $(PS4_SYSROOT)/libc-overlay -isystem $(TOOLCHAIN)/include -I$(PS4_KIT_DIR)/gpu -I$(PS4_MESA_SRC)/include -std=c++20 -O2 -Wall -Wextra -c -o $@ $<

eboot.bin: $(OBJS) $(ZLIB_PS4_OBJECT) $(PS4_KIT_OBJECTS)
	ld.lld $(OBJS) $(ZLIB_PS4_OBJECT) $(PS4_KIT_OBJECTS) -o $(INTDIR)/app.elf $(LDFLAGS) $(PS4_KIT_LINK_FLAGS)
	$(BINDIR)/create-fself -in=$(INTDIR)/app.elf -out=$(INTDIR)/app.oelf --eboot "$@" --paid 0x3800000000000011

sce_sys/param.sfo: Makefile
	mkdir -p sce_sys
	$(BINDIR)/PkgTool.Core sfo_new $@
	$(BINDIR)/PkgTool.Core sfo_setentry $@ APP_TYPE --type Integer --maxsize 4 --value 1
	$(BINDIR)/PkgTool.Core sfo_setentry $@ APP_VER --type Utf8 --maxsize 8 --value '$(VERSION)'
	$(BINDIR)/PkgTool.Core sfo_setentry $@ ATTRIBUTE --type Integer --maxsize 4 --value 0
	$(BINDIR)/PkgTool.Core sfo_setentry $@ CATEGORY --type Utf8 --maxsize 4 --value gd
	$(BINDIR)/PkgTool.Core sfo_setentry $@ CONTENT_ID --type Utf8 --maxsize 48 --value '$(CONTENT_ID)'
	$(BINDIR)/PkgTool.Core sfo_setentry $@ DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
	$(BINDIR)/PkgTool.Core sfo_setentry $@ SYSTEM_VER --type Integer --maxsize 4 --value 0
	$(BINDIR)/PkgTool.Core sfo_setentry $@ TITLE --type Utf8 --maxsize 128 --value '$(TITLE)'
	$(BINDIR)/PkgTool.Core sfo_setentry $@ TITLE_ID --type Utf8 --maxsize 12 --value '$(TITLE_ID)'
	$(BINDIR)/PkgTool.Core sfo_setentry $@ VERSION --type Utf8 --maxsize 8 --value '$(VERSION)'

sce_sys/icon0.png: package-assets/icon0.png
	mkdir -p sce_sys
	cp $< $@

sce_module/libc.prx: $(RUNTIME_MODULE_DIR)/libc.prx
	mkdir -p sce_module
	test -s $<
	cp $< $@

sce_module/libSceFios2.prx: $(RUNTIME_MODULE_DIR)/libSceFios2.prx
	mkdir -p sce_module
	test -s $<
	cp $< $@

sce_sys/about/right.sprx: package-assets/right.sprx
	mkdir -p sce_sys/about
	test -s $<
	cp $< $@

pkg.gp4: eboot.bin sce_module/libc.prx sce_module/libSceFios2.prx sce_sys/about/right.sprx sce_sys/param.sfo sce_sys/icon0.png assets/shaders/triangle.vert.sb assets/shaders/triangle.frag.sb
	$(BINDIR)/create-gp4 -out $@ --content-id=$(CONTENT_ID) --files "eboot.bin sce_module/libc.prx sce_module/libSceFios2.prx sce_sys/about/right.sprx sce_sys/param.sfo sce_sys/icon0.png assets/shaders/triangle.vert.sb assets/shaders/triangle.frag.sb"

$(CONTENT_ID).pkg: pkg.gp4
	$(BINDIR)/PkgTool.Core pkg_build $< .

pkg: $(CONTENT_ID).pkg

clean:
	rm -rf $(INTDIR) eboot.bin pkg.gp4 sce_module/libc.prx sce_module/libSceFios2.prx sce_sys/about/right.sprx sce_sys/param.sfo sce_sys/icon0.png assets/shaders/triangle.vert.spv assets/shaders/triangle.frag.spv assets/shaders/triangle.vert.sb assets/shaders/triangle.frag.sb $(CONTENT_ID).pkg
