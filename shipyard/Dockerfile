FROM gcr.io/distroless/cc-debian13:nonroot@sha256:147226966a55b5d45e282d5c504872f2b0abcc2ef2a3a7eba44f8e175f872bdd AS runtime

FROM debian:trixie-slim@sha256:8aa5a7bf5a1955bddbe7d74fcdd0b91ab30e74362a8b73af672b0481b35b44a0 AS build
COPY --from=runtime /etc/ssl/certs/ca-certificates.crt /etc/ssl/certs/ca-certificates.crt
# Use a signed, dated package archive to pin the build toolchain and its dependencies.
RUN rm /etc/apt/sources.list.d/debian.sources \
    && printf '%s\n' 'deb https://snapshot.debian.org/archive/debian/20261212T000000Z/ trixie main' \
       > /etc/apt/sources.list.d/shipyard.list \
    && apt-get update \
    && apt-get install -y --no-install-recommends cmake g++ make libssl-dev python3 \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY CMakeLists.txt ./
COPY include/ ./include/
COPY src/ ./src/
COPY vendor/ ./vendor/
COPY rules/ ./rules/
COPY schemas/ ./schemas/
COPY stock/ ./stock/
COPY fixtures/v3/ ./fixtures/v3/
COPY tests/ ./tests/

RUN cmake -S . -B /build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DCMAKE_CXX_FLAGS=-Werror \
    && cmake --build /build --parallel 2 \
    && ctest --test-dir /build --output-on-failure \
    && DESTDIR=/install cmake --build /build --target install/strip --parallel 2

ARG VCS_REF
ARG RULES_SHA256
RUN printf '%s\n' "$VCS_REF" | grep -Eq '^[0-9a-f]{40}$' \
    && printf '%s  %s\n' "$RULES_SHA256" /install/usr/local/share/apsis/shipyard/rules/apsis-rules-v4.json \
       | sha256sum --check --strict

FROM runtime
ARG VCS_REF
ARG RULES_SHA256
LABEL org.opencontainers.image.revision="$VCS_REF" \
      org.apsis.shipyard.rules.sha256="$RULES_SHA256"
COPY --from=build /install/usr/local/ /usr/local/
USER 65532:65532
RUN ["/usr/local/bin/shipyard", "selftest"]
EXPOSE 8080/tcp
ENTRYPOINT ["/usr/local/bin/shipyard"]
CMD ["serve", "--bind", "0.0.0.0"]
