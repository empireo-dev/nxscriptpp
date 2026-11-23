zlib 1.4
========

Upstream source: https://zlib.net/zlib-1.4.tar.xz
Archive SHA256: 4f11c512053d7bab8d9e9b89bde3575add3e4c50a383b42ef6cb837035fc5a7c

The unchanged source archive is included in this repository. Its license permits
redistribution; the original copyright and license notices are preserved both
in the archive and in LICENSE alongside it.

CMake automatically extracts and builds zlib through its upstream CMake project
on Linux and Windows. Only ZLIB::ZLIBSTATIC is linked into nxscriptpp. No manual
zlib installation, extra executable, DLL or runtime initialization is needed.
Compression/decompression stream state will be managed by the processing tool
when it is implemented.
