ARG ARCH=aarch64
ARG VERSION=12.10.0
ARG UBUNTU_VERSION=24.04
ARG REPO=axisecp
ARG SDK=acap-native-sdk

FROM $REPO/$SDK:$VERSION-$ARCH-ubuntu$UBUNTU_VERSION

RUN apt-get update && DEBIAN_FRONTEND=noninteractive \
    apt-get install -y --no-install-recommends \
        git cmake curl ca-certificates && \
    rm -rf /var/lib/apt/lists/*

# --- whisper.cpp: static CPU-only libs cross-compiled with the SDK toolchain
ARG WHISPER_VERSION=v1.9.6
WORKDIR /opt/build
RUN git clone --depth 1 --branch $WHISPER_VERSION \
        https://github.com/ggml-org/whisper.cpp.git
RUN . /opt/axis/acapsdk/environment-setup* && \
    cd whisper.cpp && \
    cmake -B build \
        -DCMAKE_SYSTEM_NAME=Linux \
        -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
        -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_SHARED_LIBS=OFF \
        -DGGML_NATIVE=OFF \
        -DGGML_OPENMP=OFF \
        -DWHISPER_BUILD_EXAMPLES=OFF \
        -DWHISPER_BUILD_TESTS=OFF && \
    cmake --build build -j"$(nproc)"

# --- Whisper model (bundled into the .eap)
# base.en beats tiny.en on names/numbers at ~2x CPU and still streams on
# ARTPEC-8/9; small.en is too slow for live captions. Any ggml-*.bin is detected.
ARG MODEL=ggml-base.en-q5_1.bin
RUN mkdir -p /opt/model && \
    curl -fsSL -o /opt/model/$MODEL \
        "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/$MODEL"

# --- Building the ACAP application
COPY common/app /opt/app/
COPY aarch64/app/manifest.json /opt/app/manifest.json
WORKDIR /opt/app
RUN mkdir -p whisper/lib whisper/include && \
    cp $(find /opt/build/whisper.cpp/build -name 'lib*.a') whisper/lib/ && \
    cp /opt/build/whisper.cpp/include/whisper.h whisper/include/ && \
    cp /opt/build/whisper.cpp/ggml/include/*.h whisper/include/ && \
    cp /opt/model/$MODEL .
# The camera shows only the package's LICENSE, so whisper.cpp's license
# (from the source that was built) and the model's go into it, after the
# app's own license.
RUN { printf '\n\n==== Third-party software in this package ====\n\n'; \
      printf 'whisper.cpp and ggml %s, linked into the app.\n' "$WHISPER_VERSION"; \
      printf 'Source: https://github.com/ggml-org/whisper.cpp/tree/%s\n' "$WHISPER_VERSION"; \
      printf 'License: MIT, below.\n\n'; \
      cat /opt/build/whisper.cpp/LICENSE; \
      printf '\n\n---- %s ----\n\n' "$MODEL"; \
      printf 'The Whisper model by OpenAI, converted to ggml by the whisper.cpp project.\n'; \
      printf 'Source: https://huggingface.co/ggerganov/whisper.cpp\n'; \
      printf 'Original: https://github.com/openai/whisper\n'; \
      printf 'License: MIT, below.\n\n'; \
      curl -fsSL https://raw.githubusercontent.com/openai/whisper/v20250625/LICENSE; } >> LICENSE
# AXIS OS sends no caching rules with the .js and .css files, so after an update a
# browser could go on using those of the version before. The pages therefore ask
# for them with a fingerprint of the page files behind the name.
RUN v=$(find /opt/app/html -type f | LC_ALL=C sort | xargs cat | md5sum | cut -c1-8) && \
    find /opt/app/html -name '*.html' -exec sed -i -E "s/((href|src)=\"[^\":?#]+\.(js|css))\"/\1?v=$v\"/g" {} + && \
    grep -rqF "?v=$v" /opt/app/html

RUN . /opt/axis/acapsdk/environment-setup* && \
    acap-build . -a $MODEL
