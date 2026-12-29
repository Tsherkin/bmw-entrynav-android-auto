# SPDX-License-Identifier: GPL-3.0-or-later
# The dependency build uses an ignored source copy. No network or device access.
SDK := build/aasdk
GENERATED := build/generated
LIBDIRS := $(SDK)/lib$(if $(DEPS),:$(DEPS)/lib)
ENV = LD_LIBRARY_PATH="$(LIBDIRS)$${LD_LIBRARY_PATH:+:$$LD_LIBRARY_PATH}"
CPPFLAGS += -Isession -isystem $(SDK)/include -isystem $(GENERATED) -DBOOST_ALL_DYN_LINK
WARN := -Wall -Wextra -Werror -MMD -MP
CXXFLAGS += -std=c++14 -O1 $(WARN) $(shell pkg-config --cflags libusb-1.0)
LDFLAGS += -L$(SDK)/lib -Wl,-rpath-link,$(SDK)/lib
LDLIBS := -laasdk -laasdk_proto -lprotobuf -lboost_system -lssl -lcrypto -pthread
MEDIA := libavcodec libavutil sdl2
ifneq ($(DEPS),)
CPPFLAGS += -isystem "$(DEPS)/include"
LDFLAGS += -L"$(DEPS)/lib" -Wl,-rpath-link,"$(DEPS)/lib"
endif

.PHONY: all sdk test demo phone-tools-test phone-version
all: build/receiver build/peer
build:
	mkdir -p $@

$(SDK)/.prepared: prepare_sdk.py aasdk.patch | build
	python3 -B prepare_sdk.py "$(AASDK_REPO)"
	touch $@
sdk: $(GENERATED)/.ready
$(GENERATED)/.ready: $(SDK)/.prepared
	$(ENV) cmake -S $(SDK) -B $(GENERATED) -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
		-DCMAKE_POLICY_DEFAULT_CMP0167=OLD -DCMAKE_PREFIX_PATH="$(DEPS)"
	+$(ENV) cmake --build $(GENERATED)
	touch $@

build/h264_stream.o: h264_stream.c | build
	$(CC) -std=c11 -O2 $(WARN) $(shell pkg-config --cflags libavcodec libavutil) -c $< -o $@
build/%.o: %.cpp $(GENERATED)/.ready
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@
build/receiver.o: CXXFLAGS += $(shell pkg-config --cflags $(MEDIA))
build/receiver: build/receiver.o build/h264_stream.o
	$(CXX) $(LDFLAGS) $^ $(LDLIBS) $(shell pkg-config --libs $(MEDIA)) -o $@
build/peer: build/peer.o
	$(CXX) $(LDFLAGS) $^ $(LDLIBS) -o $@
test demo: all
	$(ENV) python3 -B run.py $@

build/aoa-check: aoa_check.cpp | build
	$(CXX) $(CXXFLAGS) $< $(shell pkg-config --libs libusb-1.0) -o $@
phone-tools-test: build/aoa-check
	./build/aoa-check --self-test
	python3 -B -m unittest -v test_phone_check
phone-version:
	python3 -B phone_check.py

-include build/*.d

.PHONY: baseline-test arm arm-test
baseline-test:
	python3 -B -m unittest discover -s arm -p test_baseline.py -v

arm: sdk
	@test -n "$(ARM_DEPS)" || { echo "Set ARM_DEPS as described in arm/README.md"; exit 1; }
	ARM_DEPS="$(ARM_DEPS)" python3 -B arm/build.py
arm-test: arm build/peer
	$(ENV) ARM_DEPS="$(ARM_DEPS)" python3 -B run.py arm
