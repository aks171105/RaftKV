FROM ubuntu:24.04@sha256:541f4bc68ba6724c7bbf055e3f8e9fd1be134f690a5521a22e7904249ed82f09 AS dev
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends build-essential cmake ninja-build pkg-config libgrpc++-dev protobuf-compiler protobuf-compiler-grpc libprotobuf-dev libgtest-dev clang-format ca-certificates zlib1g-dev && rm -rf /var/lib/apt/lists/*
WORKDIR /work

FROM dev AS test
COPY CMakeLists.txt kv.proto .clang-format ./
COPY src src
COPY tests tests
ARG TYPE=Release
ARG SAN=
RUN cmake -S . -B /build -G Ninja -DCMAKE_BUILD_TYPE=$TYPE -DSAN=$SAN && cmake --build /build -j3
CMD ["ctest","--test-dir","/build","--output-on-failure"]

FROM test AS bundle
RUN mkdir /libs && ldd /build/raftkv_* | awk '/=> \// {print $3}' | sort -u | xargs -r cp -L -t /libs

FROM ubuntu:24.04@sha256:541f4bc68ba6724c7bbf055e3f8e9fd1be134f690a5521a22e7904249ed82f09
COPY --from=bundle /libs/ /usr/local/lib/
RUN ldconfig
COPY --from=bundle /build/raftkv_* /usr/local/bin/
CMD ["raftkv_server"]
