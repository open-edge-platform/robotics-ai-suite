/******************************************************************************
 * Copyright (c) 2011, Duane Merrill.  All rights reserved.
 * Copyright (c) 2011-2018, NVIDIA CORPORATION.  All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *     * Redistributions of source code must retain the above copyright
 *       notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above copyright
 *       notice, this list of conditions and the following disclaimer in the
 *       documentation and/or other materials provided with the distribution.
 *     * Neither the name of the NVIDIA CORPORATION nor the
 *       names of its contributors may be used to endorse or promote products
 *       derived from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL NVIDIA CORPORATION BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 ******************************************************************************/

#ifndef __PCL_ONEAPI_DOUBLE_BUFFER_H__
#define __PCL_ONEAPI_DOUBLE_BUFFER_H__

#pragma once

/**
 * \brief Double-buffer storage wrapper for multi-pass stream transformations that
 * require more than one storage array for streaming intermediate results back and
 * forth.
 *
 * Many multi-pass computations require a pair of "ping-pong" storage
 * buffers (e.g., one for reading from and the other for writing to, and then
 * vice-versa for the subsequent pass).  This structure wraps a set of device
 * buffers and a "selector" member to track which is "current".
 */
template <typename T>
struct DoubleBuffer {
  /// Pair of device buffer pointers
  T* d_buffers[2];

  ///  Selector into \p d_buffers (i.e., the active/valid buffer)
  int selector;

  /// \brief Constructor
  PCL_ONEAPI_ALWAYS_INLINE
  DoubleBuffer()
  {
    selector = 0;
    d_buffers[0] = NULL;
    d_buffers[1] = NULL;
  }

  /// \brief Constructor
  PCL_ONEAPI_ALWAYS_INLINE
  DoubleBuffer(T* d_current,   ///< The currently valid buffer
               T* d_alternate) ///< Alternate storage buffer of the same size
                               ///< as \p d_current
  {
    selector = 0;
    d_buffers[0] = d_current;
    d_buffers[1] = d_alternate;
  }

  /// \brief Return pointer to the currently valid buffer
  PCL_ONEAPI_ALWAYS_INLINE T*
  Current() const
  {
    return d_buffers[selector];
  }

  /// \brief Return pointer to the currently invalid buffer
  PCL_ONEAPI_ALWAYS_INLINE T*
  Alternate() const
  {
    return d_buffers[selector ^ 1];
  }
};

__inline__ int
GetFinalSelector(int selector)
{
  return (selector + 1) & 1;
}

template <typename T>
__inline__ T*
GetFinalOutput(const DoubleBuffer<T>& buffer)
{
  const int final_selector = GetFinalSelector(buffer.selector);
  return buffer.d_buffers[final_selector];
}

#endif
