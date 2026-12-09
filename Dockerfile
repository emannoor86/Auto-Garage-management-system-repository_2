FROM ubuntu:24.04 AS build
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    g++ cmake make ca-certificates curl libcpp-httplib-dev nlohmann-json3-dev \
    libmariadb-dev libssl-dev && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY backend ./backend
RUN g++ -std=c++17 -O2 -Wall -Wextra -I/usr/include -I/usr/include/mariadb \
    backend/main.cpp -o /garage-server -lcpp-httplib -lmariadb -lssl -lcrypto -pthread

FROM ubuntu:24.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    libcpp-httplib0.14 libmariadb3 libssl3 ca-certificates && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY --from=build /garage-server /app/garage-server
COPY frontend /app/frontend
EXPOSE 8080
CMD ["/app/garage-server"]
