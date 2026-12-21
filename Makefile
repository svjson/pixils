BUILD_TYPE ?= Release
FILTER ?=
GTEST_FILTER_ARG := $(if $(FILTER),--gtest_filter=$(FILTER),)
PREFIX ?= $(HOME)/.local
CMAKE_BUILD_PARALLEL_LEVEL ?= 1
export CMAKE_BUILD_PARALLEL_LEVEL
CTEST_PARALLEL_LEVEL ?= $(shell nproc)
LOOM ?= loom

ANDROID_HOME ?= $(HOME)/Android/Sdk
ANDROID_NDK_VERSION ?= 29.0.14206865
ANDROID_API ?= 24
ANDROID_COMPILE_API ?= 36
ANDROID_ABI ?= arm64-v8a
ANDROID_TOOLCHAIN := $(ANDROID_HOME)/ndk/$(ANDROID_NDK_VERSION)/build/cmake/android.toolchain.cmake
ANDROID_SDK_PLATFORM := $(ANDROID_HOME)/platforms/android-$(ANDROID_COMPILE_API)/source.properties
ANDROID_BUILD_DIR := build/android-arm64
ANDROID_DOWNLOADS := $(ANDROID_BUILD_DIR)/downloads
ANDROID_DEPS := $(ANDROID_BUILD_DIR)/third_party
ANDROID_STAGE := $(abspath $(ANDROID_BUILD_DIR)/stage)
ANDROID_FREETYPE_PREFIX := $(abspath $(ANDROID_DEPS)/freetype)
ANDROID_CMAKE_PREFIXES = $(abspath $(ROO_ANDROID_SDK));$(abspath $(ANDROID_DEPS)/SDL3);$(abspath $(ANDROID_DEPS)/SDL3_image);$(abspath $(ANDROID_DEPS)/SDL3_mixer);$(ANDROID_FREETYPE_PREFIX)
ANDROID_APK_BUILD_DIR := $(ANDROID_BUILD_DIR)/apk
ANDROID_APK_JNI_DIR := $(abspath $(ANDROID_APK_BUILD_DIR)/jniLibs)
ANDROID_APK_NATIVE_DIR := $(ANDROID_APK_JNI_DIR)/arm64-v8a
ANDROID_APK_RES_DIR := $(abspath $(ANDROID_APK_BUILD_DIR)/res)
ANDROID_APK_ASSET_DIR := $(abspath $(ANDROID_APK_BUILD_DIR)/assets)
ANDROID_APK_BRIDGE := $(ANDROID_APK_BUILD_DIR)/bridge/libmain.so
ANDROID_APK_OUTPUT ?= $(ANDROID_APK_BUILD_DIR)/app-debug.apk
ANDROID_APK_DISTRIBUTION ?=
ANDROID_APK_ICON ?=
ANDROID_APK_HAS_ICON = $(if $(strip $(ANDROID_APK_ICON)),true,false)
ANDROID_APK_VERSION_CODE ?= 1
ANDROID_APK_VERSION_NAME ?= 0.1.0
ANDROID_APK_ORIENTATION ?= sensorLandscape
ANDROID_READ_ELF := $(ANDROID_HOME)/ndk/$(ANDROID_NDK_VERSION)/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf
ANDROID_NDK_LIB_DIR := $(ANDROID_HOME)/ndk/$(ANDROID_NDK_VERSION)/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/aarch64-linux-android

SDL3_ANDROID_ZIP := $(ANDROID_DOWNLOADS)/SDL3-devel-3.4.14-android.zip
SDL3_IMAGE_ANDROID_ZIP := $(ANDROID_DOWNLOADS)/SDL3_image-devel-3.4.4-android.zip
SDL3_MIXER_ANDROID_ZIP := $(ANDROID_DOWNLOADS)/SDL3_mixer-devel-3.2.4-android.zip
FREETYPE_ANDROID_ARCHIVE := $(ANDROID_DOWNLOADS)/freetype-2.14.3.tar.xz

CORE_TEST_BINARY := build/lib/pixils/test/testpixils
ifeq ($(OS),Windows_NT)
  CORE_TEST_BINARY := build/lib/pixils/test/testpixils.exe
endif

.PHONY: configure build install test test-core test-libraries test-examples \
	test-cmake test-proof test-proof-libraries test-proof-examples benchmark \
	assets clean configure-android-arm64 build-android-arm64 android-wrapper \
	package-android-arm64

configure:
	cmake -S . -B build \
		-DCMAKE_BUILD_TYPE=$(BUILD_TYPE) \
		-DCMAKE_INSTALL_PREFIX=$(PREFIX) \
		-DCMAKE_PREFIX_PATH=$(PREFIX)

build:
	cmake --build build

install:
	cmake --build build --target install
	$(LOOM) install lib/pixils
	$(LOOM) install lib/pixils-form
	$(LOOM) install lib/pixils-tilemap
	$(LOOM) install lib/pixils-tilemap-project
	$(LOOM) install lib/pixils-runner
	$(LOOM) install lib/pixils-test

test: test-core test-libraries test-examples

test-core: build
	$(if $(FILTER),$(CORE_TEST_BINARY) $(GTEST_FILTER_ARG),cd build && ctest --output-on-failure --parallel $(CTEST_PARALLEL_LEVEL) -L core)

test-libraries: build
	cd build && ctest --output-on-failure --parallel $(CTEST_PARALLEL_LEVEL) -L libraries
	sh scripts/run_proof_tests.sh --root lib

test-examples: build
	cd build && ctest --output-on-failure --parallel $(CTEST_PARALLEL_LEVEL) -L examples
	sh scripts/run_proof_tests.sh --root examples

test-cmake: build
	cd build && ctest --output-on-failure --parallel $(CTEST_PARALLEL_LEVEL)

test-proof: build
	sh scripts/run_proof_tests.sh

test-proof-libraries: build
	sh scripts/run_proof_tests.sh --root lib

test-proof-examples: build
	sh scripts/run_proof_tests.sh --root examples

benchmark:
	cmake --build build --target benchmarkpixils
	build/lib/pixils/benchmark/benchmarkpixils $(BENCHMARK_ARGS)

assets:
	bash scripts/generate_assets.sh

clean:
	rm -rf build

$(SDL3_ANDROID_ZIP):
	mkdir -p $(ANDROID_DOWNLOADS)
	curl --fail --location --silent --show-error --retry 2 --output "$@.part" https://www.libsdl.org/release/SDL3-devel-3.4.14-android.zip
	printf '%s  %s\n' e41691e75433b2a0a75685781bed2160fe4a85f75f3803f7f43d1811e212e3ef "$@.part" | sha256sum -c -
	mv "$@.part" "$@"

$(SDL3_IMAGE_ANDROID_ZIP):
	mkdir -p $(ANDROID_DOWNLOADS)
	curl --fail --location --silent --show-error --retry 2 --output "$@.part" https://www.libsdl.org/projects/SDL_image/release/SDL3_image-devel-3.4.4-android.zip
	printf '%s  %s\n' a0d1e27d4529c2bbc3e4ac72d2e6c0dd474b32cfe2586d22c4228a34224d1f57 "$@.part" | sha256sum -c -
	mv "$@.part" "$@"

$(SDL3_MIXER_ANDROID_ZIP):
	mkdir -p $(ANDROID_DOWNLOADS)
	curl --fail --location --silent --show-error --retry 2 --output "$@.part" https://www.libsdl.org/projects/SDL_mixer/release/SDL3_mixer-devel-3.2.4-android.zip
	printf '%s  %s\n' b7f9f1ee5162a0492e71941f2cbdc50ec256ef15c0e995ca72c7e519eebd810d "$@.part" | sha256sum -c -
	mv "$@.part" "$@"

$(FREETYPE_ANDROID_ARCHIVE):
	mkdir -p $(ANDROID_DOWNLOADS)
	curl --fail --location --silent --show-error --retry 2 --output "$@.part" https://download.savannah.gnu.org/releases/freetype/freetype-2.14.3.tar.xz
	printf '%s  %s\n' 36bc4f1cc413335368ee656c42afca65c5a3987e8768cc28cf11ba775e785a5f "$@.part" | sha256sum -c -
	mv "$@.part" "$@"

$(ANDROID_DEPS)/SDL3/.ready: $(SDL3_ANDROID_ZIP)
	printf '%s  %s\n' e41691e75433b2a0a75685781bed2160fe4a85f75f3803f7f43d1811e212e3ef "$<" | sha256sum -c -
	unzip -p "$<" SDL3-3.4.14.aar > $(ANDROID_DOWNLOADS)/SDL3-3.4.14.aar
	cmake -E rm -rf $(ANDROID_DEPS)/SDL3
	python3 $(ANDROID_DOWNLOADS)/SDL3-3.4.14.aar -o $(ANDROID_DEPS)/SDL3
	touch "$@"

$(ANDROID_DEPS)/SDL3_image/.ready: $(SDL3_IMAGE_ANDROID_ZIP)
	printf '%s  %s\n' a0d1e27d4529c2bbc3e4ac72d2e6c0dd474b32cfe2586d22c4228a34224d1f57 "$<" | sha256sum -c -
	unzip -p "$<" SDL3_image-3.4.4.aar > $(ANDROID_DOWNLOADS)/SDL3_image-3.4.4.aar
	cmake -E rm -rf $(ANDROID_DEPS)/SDL3_image
	python3 $(ANDROID_DOWNLOADS)/SDL3_image-3.4.4.aar -o $(ANDROID_DEPS)/SDL3_image
	touch "$@"

$(ANDROID_DEPS)/SDL3_mixer/.ready: $(SDL3_MIXER_ANDROID_ZIP)
	printf '%s  %s\n' b7f9f1ee5162a0492e71941f2cbdc50ec256ef15c0e995ca72c7e519eebd810d "$<" | sha256sum -c -
	unzip -p "$<" SDL3_mixer-3.2.4.aar > $(ANDROID_DOWNLOADS)/SDL3_mixer-3.2.4.aar
	cmake -E rm -rf $(ANDROID_DEPS)/SDL3_mixer
	python3 $(ANDROID_DOWNLOADS)/SDL3_mixer-3.2.4.aar -o $(ANDROID_DEPS)/SDL3_mixer
	touch "$@"

$(ANDROID_DEPS)/freetype/.ready: $(FREETYPE_ANDROID_ARCHIVE)
	printf '%s  %s\n' 36bc4f1cc413335368ee656c42afca65c5a3987e8768cc28cf11ba775e785a5f "$<" | sha256sum -c -
	test -f "$(ANDROID_TOOLCHAIN)"
	mkdir -p $(ANDROID_DEPS)
	tar -xJf "$<" -C $(ANDROID_DEPS)
	cmake -S $(ANDROID_DEPS)/freetype-2.14.3 -B $(ANDROID_DEPS)/freetype-build \
		-DCMAKE_TOOLCHAIN_FILE="$(abspath $(ANDROID_TOOLCHAIN))" \
		-DANDROID_ABI=$(ANDROID_ABI) -DANDROID_PLATFORM=android-$(ANDROID_API) \
		-DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX="$(ANDROID_FREETYPE_PREFIX)" \
		-DBUILD_SHARED_LIBS=ON -DFT_DISABLE_BZIP2=ON -DFT_DISABLE_BROTLI=ON \
		-DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_PNG=ON -DFT_DISABLE_ZLIB=ON
	cmake --build $(ANDROID_DEPS)/freetype-build --parallel 1
	cmake --install $(ANDROID_DEPS)/freetype-build
	touch "$@"

configure-android-arm64: $(ANDROID_DEPS)/SDL3/.ready $(ANDROID_DEPS)/SDL3_image/.ready $(ANDROID_DEPS)/SDL3_mixer/.ready $(ANDROID_DEPS)/freetype/.ready
	test "$(ANDROID_ABI)" = arm64-v8a
	test -n "$(ROO_ANDROID_SDK)"
	test -f "$(ROO_ANDROID_SDK)/lib/cmake/roo/rooConfig.cmake"
	cmake -S . -B $(ANDROID_BUILD_DIR)/pixils \
		-DCMAKE_TOOLCHAIN_FILE="$(abspath $(ANDROID_TOOLCHAIN))" \
		-DANDROID_ABI=$(ANDROID_ABI) -DANDROID_PLATFORM=android-$(ANDROID_API) \
		-DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX="$(ANDROID_STAGE)" \
		-DCMAKE_PREFIX_PATH="$(ANDROID_CMAKE_PREFIXES)" \
		-DCMAKE_FIND_ROOT_PATH="$(ANDROID_CMAKE_PREFIXES)" \
		-DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY

build-android-arm64: configure-android-arm64
	cmake --build $(ANDROID_BUILD_DIR)/pixils --parallel 1
	cmake --install $(ANDROID_BUILD_DIR)/pixils

GRADLE_BOOTSTRAP ?= gradle
ANDROID_JAVA_HOME ?= /usr/lib/jvm/java-17-openjdk

android-wrapper:
	cd android && JAVA_HOME="$(ANDROID_JAVA_HOME)" "$(GRADLE_BOOTSTRAP)" \
		wrapper --gradle-version 8.13 --distribution-type all

$(ANDROID_SDK_PLATFORM):
	JAVA_HOME="$(ANDROID_JAVA_HOME)" "$(ANDROID_HOME)/cmdline-tools/latest/bin/sdkmanager" \
		"platforms;android-$(ANDROID_COMPILE_API)"

package-android-arm64: $(ANDROID_SDK_PLATFORM) $(ANDROID_DEPS)/SDL3/.ready $(ANDROID_DEPS)/SDL3_image/.ready $(ANDROID_DEPS)/SDL3_mixer/.ready $(ANDROID_DEPS)/freetype/.ready
	test "$(ANDROID_ABI)" = arm64-v8a
	test -f "$(ANDROID_APP_LIB)"
	test -f "$(ANDROID_STAGE)/lib/libpixils.so"
	test -n "$(ANDROID_APK_ID)"
	test -n "$(ANDROID_APK_LABEL)"
	test -f "$(ANDROID_TOOLCHAIN)"
	test -f "$(ANDROID_READ_ELF)"
	cmake -S android/bridge -B $(ANDROID_APK_BUILD_DIR)/bridge \
		-DCMAKE_TOOLCHAIN_FILE="$(abspath $(ANDROID_TOOLCHAIN))" \
		-DANDROID_ABI=$(ANDROID_ABI) -DANDROID_PLATFORM=android-$(ANDROID_API) \
		-DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Release \
		-DGAME_LIBRARY="$(abspath $(ANDROID_APP_LIB))" \
		-DCMAKE_PREFIX_PATH="$(ANDROID_CMAKE_PREFIXES)" \
		-DCMAKE_FIND_ROOT_PATH="$(ANDROID_CMAKE_PREFIXES)" \
		-DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY
	cmake --build $(ANDROID_APK_BUILD_DIR)/bridge --target main --parallel 1
	python3 android/stage_native_libraries.py \
		--game-lib-dir "$(abspath $(dir $(ANDROID_APP_LIB)))" \
		--bridge "$(abspath $(ANDROID_APK_BRIDGE))" \
		--search-dir "$(ANDROID_STAGE)/lib" \
		--search-dir "$(abspath $(ANDROID_DEPS)/SDL3/lib/arm64-v8a)" \
		--search-dir "$(abspath $(ANDROID_DEPS)/SDL3_image/lib/arm64-v8a)" \
		--search-dir "$(abspath $(ANDROID_DEPS)/SDL3_mixer/lib/arm64-v8a)" \
		--search-dir "$(ANDROID_FREETYPE_PREFIX)/lib" \
		--search-dir "$(ANDROID_NDK_LIB_DIR)" \
		--readelf "$(ANDROID_READ_ELF)" \
		--output "$(ANDROID_APK_NATIVE_DIR)"
	python3 android/stage_assets.py \
		--distribution "$(ANDROID_APK_DISTRIBUTION)" \
		--output "$(ANDROID_APK_ASSET_DIR)"
	"$(ANDROID_JAVA_HOME)/bin/java" -Djava.awt.headless=true \
		android/LauncherIcons.java "$(ANDROID_APK_RES_DIR)" "$(ANDROID_APK_ICON)"
	JAVA_HOME="$(ANDROID_JAVA_HOME)" ANDROID_HOME="$(ANDROID_HOME)" \
		./android/gradlew --no-daemon --max-workers=1 -p android \
		:app:assembleDebug \
		-PapplicationId="$(ANDROID_APK_ID)" \
		-PcompileSdk="$(ANDROID_COMPILE_API)" \
		-PapplicationLabel="$(ANDROID_APK_LABEL)" \
		-PversionCode="$(ANDROID_APK_VERSION_CODE)" \
		-PversionName="$(ANDROID_APK_VERSION_NAME)" \
		-PscreenOrientation="$(ANDROID_APK_ORIENTATION)" \
		-PnativeLibDir="$(ANDROID_APK_JNI_DIR)" \
		-PassetDir="$(ANDROID_APK_ASSET_DIR)" \
		-PiconResDir="$(ANDROID_APK_RES_DIR)" \
		-PlauncherIconEnabled="$(ANDROID_APK_HAS_ICON)" \
		-PsdlAar="$(abspath $(ANDROID_DOWNLOADS)/SDL3-3.4.14.aar)"
	python3 android/verify_assets.py \
		--distribution "$(ANDROID_APK_DISTRIBUTION)" \
		--apk android/app/build/outputs/apk/debug/app-debug.apk
	mkdir -p "$(dir $(ANDROID_APK_OUTPUT))"
	cmake -E copy_if_different android/app/build/outputs/apk/debug/app-debug.apk "$(ANDROID_APK_OUTPUT)"
