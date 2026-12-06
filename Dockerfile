# Pinned toolchain (official GCC 13.3.0 image). The project has zero third-party dependencies.
FROM gcc:13.3.0
WORKDIR /app
COPY . .
RUN make build
CMD ["make", "run"]
