# Clean Package Builders

The Ubuntu, Debian, and Fedora images build packages from a clean source
snapshot, compile DPCPP unit tests, install the generated runtime and
development packages, and compile downstream shared and static consumers against
the installed CMake package.

Export Ubuntu DEB and TGZ artifacts (for all configured `UBUNTU_VERSIONS` —
`22.04`, `24.04`, and `26.04` — or a single release):

```sh
make container-package-ubuntu
# Or for a single Ubuntu release (e.g. 26.04 Resolute):
make container-package-ubuntu-26.04

# Direct BuildKit invocation:
docker build \
  --build-arg UBUNTU_IMAGE=ubuntu:26.04 \
  --file containers/packaging/Dockerfile.ubuntu \
  --target artifacts \
  --output type=local,dest=build/packages/ubuntu-26.04 \
  .
```

Export Debian Trixie DEB and TGZ artifacts:

```sh
make container-package-debian
# Or for Debian Trixie explicitly:
make container-package-debian-trixie
```

Export Fedora RPM artifacts (for all configured `FEDORA_VERSIONS` — `44` and
`45` — or a single release):

```sh
make container-package-fedora
# Or for a single Fedora release (e.g. Fedora 45):
make container-package-fedora-45

# Direct BuildKit invocation:
docker build \
  --build-arg FEDORA_IMAGE=fedora:45 \
  --file containers/packaging/Dockerfile.fedora \
  --target artifacts \
  --output type=local,dest=build/packages/fedora-45 \
  .
```

The builders install the latest unpinned oneAPI DPC++ compiler, oneDPL, and
oneTBB development packages (`Dockerfile.ubuntu` defaults to Ubuntu 24.04 when
`UBUNTU_IMAGE` is omitted; `Dockerfile.fedora` defaults to Fedora 45 when
`FEDORA_IMAGE` is omitted). BuildKit writes only the final packages to the
selected output directory; compiler layers remain in Docker's build cache. Each
output also includes `SHA256SUMS` covering all generated packages.

Run the packaged DPCPP unit tests and shared/static consumers on an Intel Level
Zero GPU:

```sh
make container-validate-ubuntu-26.04
make container-validate-debian-trixie
make container-validate-fedora-44
make container-validate-fedora-45

# Or across each configured distribution family:
make container-validate-ubuntu
make container-validate-debian
make container-validate-fedora
```

The consumer runs stock FLANN and the oneAPI index in the same process and
compares their k-nearest-neighbor results. The default device selector is
`level_zero:gpu`, so validation fails instead of falling back to a CPU device.
