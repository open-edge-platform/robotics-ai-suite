# Third-Party Notices and Attribution

This repository contains and derives from the following third-party open-source
software components. Their original copyright notices and licenses are preserved
in the corresponding source files and reproduced below.

---

## 1. Direct LiDAR-Inertial Odometry (DLIO) & NanoGICP

- **Upstream Repository**: <https://github.com/vectr-ucla/direct_lidar_inertial_odometry>
- **Publication**: Kenny Chen, Ryan Nemiroff, and Brett T. Lopez, *"Direct LiDAR-Inertial Odometry: Lightweight LIO with Continuous-Time Motion Correction,"* IEEE International Conference on Robotics and Automation (ICRA), 2023.
- **License**: MIT License
- **Files**: `src/dlio_core/include/dlio/{dlio.h,odom_cpu.h}`, `src/dlio_core/src/dlio/odom_cpu.cc`, `src/dlio_core/include/nano_gicp/{lsq_registration.h,nano_gicp.h,nanoflann_adaptor.h}`, `src/dlio_core/src/nano_gicp/{lsq_registration.cc,nano_gicp.cc,nanoflann.cc}`, and Intel oneAPI SYCL derivatives in `src/dlio_core/{include,src}/{dlio,nano_gicp}/oneapi/`.

```text
MIT License

Copyright (c) 2022 Kenny J. Chen, Ryan Nemiroff, Brett T. Lopez
The Verifiable & Control-Theoretic Robotics (VECTR) Lab
University of California, Los Angeles

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

---

## 2. fast_gicp (via NanoGICP)

- **Upstream Repository**: <https://github.com/SMRT-AIST/fast_gicp>
- **License**: BSD 3-Clause License
- **Attribution**: `LsqRegistration` and GICP covariance regularization in `nano_gicp` build on Kenji Koide's `fast_gicp` implementation.

```text
BSD 3-Clause License

Copyright (c) 2021, Kenji Koide
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

---

## 3. nanoflann

- **Upstream Repository**: <https://github.com/jlblancoc/nanoflann>
- **License**: BSD 2-Clause License
- **Files**: `src/dlio_core/include/nano_gicp/nanoflann.h`

```text
Software License Agreement (BSD License)

Copyright 2008-2009  Marius Muja (mariusm@cs.ubc.ca). All rights reserved.
Copyright 2008-2009  David G. Lowe (lowe@cs.ubc.ca). All rights reserved.
Copyright 2011-2022  Jose Luis Blanco (joseluisblancoc@gmail.com).
  All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```
