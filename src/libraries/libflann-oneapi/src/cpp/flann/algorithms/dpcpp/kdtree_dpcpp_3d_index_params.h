/**********************************************************************
 * Copyright (c) 2021 Intel Corporation. All Rights Reserved
 *
 * THE BSD LICENSE
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *************************************************************************/

#ifndef FLANN_KDTREE_DPCPP_3D_INDEX_PARAMS_H_
#define FLANN_KDTREE_DPCPP_3D_INDEX_PARAMS_H_

#include "flann/util/params.h"
#include "flann/defines.h"

namespace flann
{

constexpr flann_algorithm_t FLANN_INDEX_KDTREE_ONEAPI = static_cast<flann_algorithm_t>(8);

struct KDTreeDpcpp3dIndexParams : public IndexParams
{
    KDTreeDpcpp3dIndexParams(int leaf_max_size = 64, std::string device = "GPU")
    {
        (*this)["algorithm"] = FLANN_INDEX_KDTREE_ONEAPI;
        (*this)["leaf_max_size"] = leaf_max_size;
        (*this)["dim"] = 3;
        (*this)["device"] = device;
    }
};

using KDTreeOneAPI3dIndexParams = KDTreeDpcpp3dIndexParams;

} // namespace flann

#endif // FLANN_KDTREE_DPCPP_3D_INDEX_PARAMS_H_
