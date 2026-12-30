#!/bin/sh
# Run in the dev image with a private /ts build volume and read-only /work.
set -eu
cd /ts
absl=20220623.1-3.1ubuntu3.2
grpc=1.51.1-4.1build5
check_version() {
    actual=$(dpkg-query -W -f='${Version}' "$1")
    if [ "$actual" != "$2" ]; then
        echo "Review source pins: $1 is $actual, expected $2" >&2
        exit 1
    fi
}
check_version libabsl-dev "$absl"
check_version libgrpc-dev "$grpc"
if [ ! -f sources.ready ]; then
    printf '%s\n' 'deb-src http://archive.ubuntu.com/ubuntu noble main universe' \
        'deb-src http://archive.ubuntu.com/ubuntu noble-updates main universe' \
        >/etc/apt/sources.list.d/source.list
    apt-get update
    apt-get source "libabsl-dev=$absl" "libgrpc-dev=$grpc"
    touch sources.ready
fi

# Match the distribution ABI. Keep protoc and the code generator native.
flags="-fsanitize=thread -fno-omit-frame-pointer -g1"
configure() {
    cmake -G Ninja -DCMAKE_CXX_STANDARD=17 -DBUILD_SHARED_LIBS=ON \
        -DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags" \
        -DCMAKE_INSTALL_PREFIX=/ts/prefix "$@"
}
if ! patch -d abseil-20220623.1 -R --dry-run --force -p1 --fuzz=0 < /work/scripts/abseil-waiter.patch >/dev/null; then
    patch -d abseil-20220623.1 --forward -p1 --fuzz=0 < /work/scripts/abseil-waiter.patch
fi
configure -S abseil-20220623.1 -B abuild -DABSL_PROPAGATE_CXX_STD=ON
cmake --build abuild -j"${JOBS:-6}"
cmake --install abuild >absl-install.log
configure -S grpc-1.51.1 -B gbuild -DCMAKE_PREFIX_PATH=/ts/prefix \
    -DgRPC_ABSL_PROVIDER=package -DgRPC_CARES_PROVIDER=package \
    -DgRPC_PROTOBUF_PROVIDER=package -DgRPC_RE2_PROVIDER=package \
    -DgRPC_SSL_PROVIDER=package -DgRPC_ZLIB_PROVIDER=package \
    -DProtobuf_PROTOC_LIBRARY=/usr/lib/x86_64-linux-gnu/libprotoc.so.32 -DgRPC_BUILD_TESTS=OFF -DgRPC_BUILD_CODEGEN=OFF
cmake --build gbuild --target grpc++ -j"${JOBS:-6}"

cmake -S /work -B /ts/raft -G Ninja -DCMAKE_BUILD_TYPE=Debug -DSAN=thread
cmake --build /ts/raft --target unit -j2
sh /work/scripts/tsan-check.sh
