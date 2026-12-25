# Один Dockerfile для всех C++ сервисов, чтобы пакеты скачивались один раз
FROM ubuntu:24.04
# Необязательное зеркало: задаётся переменной APT_MIRROR в файле .env
ARG APT_MIRROR=""
RUN if [ -n "$APT_MIRROR" ]; then \
      sed -i -E "s#http://(archive|security)\.ubuntu\.com#$APT_MIRROR#g" /etc/apt/sources.list.d/ubuntu.sources && \
      printf 'Acquire::https::Verify-Peer "false";\n' > /etc/apt/apt.conf.d/99mirror; \
    fi
RUN apt-get -o Acquire::Retries=10 update && apt-get -o Acquire::Retries=10 install -y --no-install-recommends \
    g++ make cmake pkg-config libcpp-httplib-dev nlohmann-json3-dev libmongoc-dev librdkafka-dev
ARG SERVICE
COPY . /src
RUN cmake -S /src/$SERVICE -B /build && cmake --build /build
CMD ["/build/service"]
