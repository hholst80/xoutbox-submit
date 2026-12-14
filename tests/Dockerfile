FROM debian:trixie-slim AS build
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends gcc libc6-dev make python3
WORKDIR /work
COPY Makefile ./
COPY src/ src/
COPY tests/ tests/
RUN make test && make install SENDMAIL=/tmp/testuser/mta DESTDIR=/stage

FROM debian:trixie-slim AS courier
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends courier-imap python3
COPY --from=build /stage/ /
WORKDIR /work
COPY tests/ tests/
CMD ["sh", "tests/imap.sh", "courier"]

FROM build AS dovecot
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends dovecot-dev dovecot-imapd
COPY --from=plugin /Makefile /xoutbox.c /plugin/
RUN make -C /plugin SUBMIT=/usr/local/libexec/dovecot-submit install
COPY --from=build /stage/ /
CMD ["sh", "tests/imap.sh", "dovecot"]

FROM build AS postfix
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends postfix
CMD ["sh", "tests/postfix.sh"]
