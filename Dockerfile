# ---- build stage ----
FROM ubuntu:24.04 AS build
RUN apt-get update \
 && apt-get install -y --no-install-recommends g++ cmake make libssl-dev libsqlite3-dev libcurl4-openssl-dev \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY CMakeLists.txt ./
COPY server server
COPY third_party third_party
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j"$(nproc)"

# ---- runtime stage: small image, no compiler, non-root user ----
FROM ubuntu:24.04
RUN apt-get update \
 && apt-get install -y --no-install-recommends libssl3t64 libsqlite3-0 libcurl4t64 ca-certificates ffmpeg \
 && rm -rf /var/lib/apt/lists/* \
 && useradd --system --no-create-home --shell /usr/sbin/nologin axiom \
 && mkdir -p /data && chown axiom:axiom /data
COPY --from=build /src/build/axiom-server /usr/local/bin/axiom-server
COPY web /app/web
ENV AXIOM_DATA_DIR=/data \
    AXIOM_WEB_DIR=/app/web \
    AXIOM_PORT=8080
USER axiom
VOLUME /data
EXPOSE 8080
CMD ["axiom-server"]
