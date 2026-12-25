FROM ubuntu:24.04
RUN apt-get update && apt-get install -y g++ cmake libcpp-httplib-dev nlohmann-json3-dev libmongoc-dev pkg-config
COPY . /src
RUN cmake -S /src -B /build && cmake --build /build
CMD ["/build/order_service"]
