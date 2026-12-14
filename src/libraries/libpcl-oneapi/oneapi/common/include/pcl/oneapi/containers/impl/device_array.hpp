/*
 * Software License Agreement (BSD License)
 *
 *  Copyright (c) 2011, Willow Garage, Inc.
 *  All rights reserved.
 *
 *  Redistribution and use in source and binary forms, with or without
 *  modification, are permitted provided that the following conditions
 *  are met:
 *
 *   * Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 *   * Redistributions in binary form must reproduce the above
 *     copyright notice, this list of conditions and the following
 *     disclaimer in the documentation and/or other materials provided
 *     with the distribution.
 *   * Neither the name of Willow Garage, Inc. nor the names of its
 *     contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 *  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 *  "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 *  LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 *  FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 *  COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 *  INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 *  BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 *  LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 *  CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 *  LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
 *  ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 *  POSSIBILITY OF SUCH DAMAGE.
 *
 *  Author: Anatoly Baskeheev, Itseez Ltd, (myname.mysurname@mycompany.com)
 */

#ifndef PCL_ONEAPI_CONTAINER_DEVICE_ARRAY_IMPL_HPP_
#define PCL_ONEAPI_CONTAINER_DEVICE_ARRAY_IMPL_HPP_

namespace pcl {

namespace oneapi {

////////////////////  Inline implementations of DeviceArray //////////////////

template <class T>
inline DeviceArray<T>::DeviceArray()
{}

template <class T>
inline DeviceArray<T>::DeviceArray(std::size_t size) : DeviceMemory(size * elem_size)
{}

template <class T>
inline DeviceArray<T>::DeviceArray(std::size_t size, sycl::queue* q)
: DeviceMemory(size * elem_size, q)
{}

template <class T>
template <class A>
inline DeviceArray<T>::DeviceArray(std::size_t size, A pattern, bool wait)
: DeviceMemory(size * elem_size, pattern, wait)
{}

template <class T>
template <class A>
inline DeviceArray<T>::DeviceArray(std::size_t size,
                                   sycl::queue* q,
                                   A pattern,
                                   bool wait)
: DeviceMemory(size * elem_size, q, pattern, wait)
{}

template <class T>
inline DeviceArray<T>::DeviceArray(T* ptr, std::size_t size)
: DeviceMemory(ptr, size * elem_size)
{}

template <class T>
inline DeviceArray<T>::DeviceArray(const T* ptr, std::size_t size)
: DeviceMemory(ptr, size * elem_size)
{}

template <class T>
inline DeviceArray<T>::DeviceArray(std::size_t size, MemoryType type)
: DeviceMemory(size * elem_size, type)
{}

template <class T>
inline DeviceArray<T>::DeviceArray(const DeviceArray& other) : DeviceMemory(other)
{}

template <class T>
inline DeviceArray<T>&
DeviceArray<T>::operator=(const DeviceArray& other)
{
  DeviceMemory::operator=(other);
  return *this;
}

template <class T>
inline void
DeviceArray<T>::create(std::size_t size)
{
  DeviceMemory::create(size * elem_size);
}

template <class T>
inline void
DeviceArray<T>::create(std::size_t size, sycl::queue* q)
{
  DeviceMemory::create(size * elem_size, q);
}

template <class T>
inline void
DeviceArray<T>::create(std::size_t size, MemoryType type)
{
  DeviceMemory::create(size * elem_size, type);
}

template <class T>
inline void
DeviceArray<T>::create(std::size_t size, MemoryType type, sycl::queue* q)
{
  DeviceMemory::create(size * elem_size, type, q);
}

template <class T>
inline void
DeviceArray<T>::adopt(T* data, std::size_t size, sycl::queue& queue)
{
  DeviceMemory::adopt(data, size * elem_size, queue);
}

template <class T>
inline void
DeviceArray<T>::resize(std::size_t size)
{
  DeviceMemory::resize(size * elem_size);
}

template <class T>
inline void
DeviceArray<T>::release()
{
  DeviceMemory::release();
}

template <class T>
inline void
DeviceArray<T>::copyTo(DeviceArray& other) const
{
  DeviceMemory::copyTo(other);
}

template <class T>
inline void
DeviceArray<T>::upload(const T* host_ptr, std::size_t size)
{
  DeviceMemory::upload(host_ptr, size * elem_size);
}

template <class T>
inline bool
DeviceArray<T>::upload(const T* host_ptr,
                       std::size_t device_begin_offset,
                       std::size_t num_elements)
{
  std::size_t begin_byte_offset = device_begin_offset * sizeof(T);
  std::size_t num_bytes = num_elements * sizeof(T);
  return DeviceMemory::upload(host_ptr, begin_byte_offset, num_bytes);
}

template <class T>
inline void
DeviceArray<T>::download(T* host_ptr) const
{
  DeviceMemory::download(host_ptr);
}

template <class T>
inline bool
DeviceArray<T>::download(T* host_ptr,
                         std::size_t device_begin_offset,
                         std::size_t num_elements) const
{
  std::size_t begin_byte_offset = device_begin_offset * sizeof(T);
  std::size_t num_bytes = num_elements * sizeof(T);
  return DeviceMemory::download(host_ptr, begin_byte_offset, num_bytes);
}

template <class T>
inline void
DeviceArray<T>::clear()
{
  DeviceMemory::clear();
}

template <class T>
void
DeviceArray<T>::swap(DeviceArray& other_arg)
{
  DeviceMemory::swap(other_arg);
}

template <typename T>
void
DeviceArray<T>::insert(device_iterator<T> position,
                       device_iterator<const T> first,
                       device_iterator<const T> last)
{
  auto n = std::distance(first, last);
  if (n < 0)
    throw std::invalid_argument("Incorrect negative index of iterator distance");

  if (position == end()) {
    resize(size() + n);
    upload(first.get_buffer().data(), n * elem_size, n * elem_size);
  }
  else {
    auto old_idx = std::distance(begin(), position);
    auto remaining_elems = std::distance(position, end());

    if (remaining_elems < 0)
      throw std::invalid_argument("Incorrect negative index of iterator distance");

    DeviceArray<T> tmp(remaining_elems);
    tmp.upload(
        (T*)(position.get_buffer().data() + position.get_idx()), 0, remaining_elems);
    resize(size() + n);

    upload(first.get_buffer().data(), old_idx * elem_size, n * elem_size);
    upload(tmp.ptr(), (old_idx + n) * elem_size, remaining_elems * elem_size);
  }
}

template <class T>
inline DeviceArray<T>::
operator T*()
{
  return ptr();
}

template <class T>
inline DeviceArray<T>::
operator const T*() const
{
  return ptr();
}

template <class T>
inline std::size_t
DeviceArray<T>::size() const
{
  return sizeBytes() / sizeof(T);
}

template <class T>
inline T*
DeviceArray<T>::ptr()
{
  return DeviceMemory::ptr<T>();
}

template <class T>
inline const T*
DeviceArray<T>::ptr() const
{
  return DeviceMemory::ptr<T>();
}

template <class T>
template <class A>
inline void
DeviceArray<T>::upload(const std::vector<T, A>& data)
{
  upload(&data[0], data.size());
}

template <class T>
template <class A>
inline void
DeviceArray<T>::download(std::vector<T, A>& data) const
{
  data.resize(size());
  if (!data.empty())
    download(&data[0]);
}

///////////////////  Inline implementations of DeviceArray2D //////////////////

template <class T>
inline DeviceArray2D<T>::DeviceArray2D()
{}

template <class T>
inline DeviceArray2D<T>::DeviceArray2D(int rows, int cols)
: DeviceMemory2D(rows, cols * elem_size)
{}

template <class T>
inline DeviceArray2D<T>::DeviceArray2D(int rows, int cols, sycl::queue* q)
: DeviceMemory2D(rows, cols * elem_size, q)
{}

template <class T>
inline DeviceArray2D<T>::DeviceArray2D(int rows,
                                       int cols,
                                       void* data,
                                       std::size_t stepBytes)
: DeviceMemory2D(rows, cols * elem_size, data, stepBytes)
{}

template <class T>
inline DeviceArray2D<T>::DeviceArray2D(const DeviceArray2D& other)
: DeviceMemory2D(other)
{}

template <class T>
inline DeviceArray2D<T>&
DeviceArray2D<T>::operator=(const DeviceArray2D& other)
{
  DeviceMemory2D::operator=(other);
  return *this;
}

template <class T>
inline void
DeviceArray2D<T>::create(int rows, int cols)
{
  DeviceMemory2D::create(rows, cols * elem_size);
}

template <class T>
inline void
DeviceArray2D<T>::create(int rows, int cols, MemoryType type)
{
  DeviceMemory2D::create(rows, cols * elem_size, type);
}

template <class T>
inline void
DeviceArray2D<T>::create(int rows, int cols, sycl::queue* q)
{
  DeviceMemory2D::create(rows, cols * elem_size, q);
}

template <class T>
inline void
DeviceArray2D<T>::create(int rows, int cols, MemoryType type, sycl::queue* q)
{
  DeviceMemory2D::create(rows, cols * elem_size, type, q);
}

template <class T>
inline void
DeviceArray2D<T>::create(int rows, int cols, std::size_t stepBytes)
{
  DeviceMemory2D::create(rows, cols * elem_size, stepBytes);
}

template <class T>
inline void
DeviceArray2D<T>::release()
{
  DeviceMemory2D::release();
}

template <class T>
inline void
DeviceArray2D<T>::copyTo(DeviceArray2D& other)
{
  DeviceMemory2D::copyTo(other);
}

template <class T>
inline void
DeviceArray2D<T>::upload(const void* host_ptr,
                         std::size_t host_step,
                         int rows,
                         int cols)
{
  DeviceMemory2D::upload(host_ptr, host_step, rows, cols * elem_size);
}

template <class T>
inline void
DeviceArray2D<T>::download(void* host_ptr, std::size_t host_step)
{
  DeviceMemory2D::download(host_ptr, host_step);
}

template <class T>
template <class A>
inline void
DeviceArray2D<T>::upload(const std::vector<T, A>& data, int cols)
{
  upload(&data[0], cols * elem_size, data.size() / cols, cols);
}

template <class T>
template <class A>
inline void
DeviceArray2D<T>::download(std::vector<T, A>& data, int& elem_step)
{
  elem_step = cols();
  data.resize(cols() * rows());
  if (!data.empty())
    download(&data[0], colsBytes());
}

template <class T>
void
DeviceArray2D<T>::swap(DeviceArray2D& other_arg)
{
  DeviceMemory2D::swap(other_arg);
}

template <class T>
inline T*
DeviceArray2D<T>::ptr() const
{
  return DeviceMemory2D::ptr<T>();
}

template <class T>
inline T*
DeviceArray2D<T>::ptr(int y)
{
  return DeviceMemory2D::ptr<T>(y);
}

template <class T>
inline const T*
DeviceArray2D<T>::ptr(int y) const
{
  return DeviceMemory2D::ptr<T>(y);
}

template <class T>
inline const T*
DeviceArray2D<T>::operator[](size_t index) const
{
  return DeviceMemory2D::ptr<T>(index);
}

template <class T>
inline DeviceArray2D<T>::
operator T*()
{
  return DeviceMemory2D::ptr<T>();
}

template <class T>
inline DeviceArray2D<T>::
operator const T*() const
{
  return DeviceMemory2D::ptr<T>();
}

template <class T>
inline int
DeviceArray2D<T>::cols() const
{
  return DeviceMemory2D::colsBytes() / sizeof(T);
}

template <class T>
inline int
DeviceArray2D<T>::rows() const
{
  return DeviceMemory2D::rows();
}

template <class T>
inline std::size_t
DeviceArray2D<T>::elem_step() const
{
  return DeviceMemory2D::step() / sizeof(T);
}

} // namespace oneapi
} // namespace pcl

#endif /* PCL_ONEAPI_CONTAINER_DEVICE_ARRAY_IMPL_HPP_ */
