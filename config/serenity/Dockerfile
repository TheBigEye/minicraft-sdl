FROM ubuntu:24.04 AS dependencies

# Noble already provides the non-root ubuntu user (UID 1000).

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    autoconf automake bison build-essential ca-certificates ccache cmake curl file flex gcc-14 g++-14 git \
    e2fsprogs libgmp-dev libmpc-dev libmpfr-dev libssl-dev libtool nasm ninja-build patch pkg-config python3 rsync texinfo unzip xz-utils zlib1g-dev \
    && rm -rf /var/lib/apt/lists/* \
    && install -d -o ubuntu -g ubuntu /opt/serenity

FROM dependencies AS sdk
# Upstream checks for sudo even on the unprivileged install and Ports paths.
# Do not grant ubuntu sudo access or carry sudo into the runtime stage.
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends sudo \
    && rm -rf /var/lib/apt/lists/*
USER ubuntu
WORKDIR /opt/serenity
ENV CC=gcc-14 CXX=g++-14 MAKEJOBS=4
ARG SERENITY_REV=358eb9316dbdd2adcc61fdfcd0bccdf4b706b76f
RUN git init && git remote add origin https://github.com/SerenityOS/serenity.git \
    && git fetch --depth 1 origin "${SERENITY_REV}" && git checkout --detach FETCH_HEAD
RUN Meta/serenity.sh install x86_64 GNU
ENV PATH=/opt/serenity/Toolchain/Local/cmake/bin:$PATH
RUN cd Ports/SDL2 && ./package.sh
# BuildGNU links libc headers to the checkout; CMake's install can leave
# those links intact. Materialize them before copying the sysroot alone.
RUN set -eu; \
    include=/opt/serenity/Build/x86_64/Root/usr/include; \
    cp -aL "$include" "$include.real"; \
    rm -rf "$include"; \
    mv "$include.real" "$include"
RUN git rev-parse HEAD > /opt/serenity/SERENITY-REVISION.txt

# Do not cache the source checkout, build intermediates, or ports tarballs.
FROM dependencies AS runtime
COPY --from=sdk /opt/serenity/Toolchain/Local/x86_64 /opt/serenity/Toolchain/Local/x86_64
COPY --from=sdk /opt/serenity/Build/x86_64/Root /opt/serenity/Build/x86_64/Root
COPY --from=sdk /opt/serenity/SERENITY-REVISION.txt /opt/serenity/SERENITY-REVISION.txt
USER ubuntu
