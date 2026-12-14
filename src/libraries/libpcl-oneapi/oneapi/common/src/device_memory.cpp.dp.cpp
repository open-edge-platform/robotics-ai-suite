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
#ifdef _WIN32
#define ONEDPL_USE_PREDEFINED_POLICIES 0
#endif

#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/containers/device_memory.h>
#include <pcl/oneapi/containers/gpu_memory_manager.h>
#include <pcl/pcl_macros.h> // used for PCL_DEPRECATED

#include <sycl/sycl.hpp>

#include <cassert>

//////////////////////////    XADD    ///////////////////////////////

template <typename _Tp>
PCL_DEPRECATED(1, 16, "Removed in favour of c++11 atomics")
static inline _Tp CV_XADD(std::atomic<_Tp>* addr, std::atomic<_Tp> delta)
{
  _Tp tmp = addr->fetch_add(delta);
  return tmp;
}

////////////////////////    DeviceArray    /////////////////////////////

GpuMemoryManager* memoryManagerShared = new GpuMemoryManager(true);
GpuMemoryManager* memoryManagerDevice = new GpuMemoryManager(false);

pcl::oneapi::DeviceMemory::DeviceMemory()
: data_(nullptr)
, sizeBytes_(0)
, type_(SHARED_MEMORY)
, refcount_(nullptr)
, q_(&pcl::oneapi::getDefaultQueue())
, pooled_(false)
{}

pcl::oneapi::DeviceMemory::DeviceMemory(void* ptr_arg, std::size_t sizeBytes_arg)
: sizeBytes_(0)
, type_(SHARED_MEMORY)
, refcount_(nullptr)
, q_(&pcl::oneapi::getDefaultQueue())
, pooled_(false)
{
  create(sizeBytes_arg);

  upload(ptr_arg, sizeBytes_arg);
}

pcl::oneapi::DeviceMemory::DeviceMemory(const void* ptr_arg, std::size_t sizeBytes_arg)
: sizeBytes_(0)
, type_(SHARED_MEMORY)
, refcount_(nullptr)
, q_(&pcl::oneapi::getDefaultQueue())
, pooled_(false)
{
  create(sizeBytes_arg);

  upload(ptr_arg, sizeBytes_arg);
}

pcl::oneapi::DeviceMemory::DeviceMemory(std::size_t sizeBytes_arg)
: data_(nullptr)
, sizeBytes_(0)
, type_(SHARED_MEMORY)
, refcount_(nullptr)
, q_(&pcl::oneapi::getDefaultQueue())
, pooled_(false)
{
  create(sizeBytes_arg);
}

pcl::oneapi::DeviceMemory::DeviceMemory(std::size_t sizeBytes_arg, sycl::queue* q)
: data_(nullptr)
, sizeBytes_(0)
, type_(SHARED_MEMORY)
, refcount_(nullptr)
, q_(q ? q : &pcl::oneapi::getDefaultQueue())
, pooled_(false)
{
  create(sizeBytes_arg);
}

pcl::oneapi::DeviceMemory::DeviceMemory(std::size_t sizeBtes_arg, MemoryType type)
: data_(nullptr)
, sizeBytes_(0)
, type_(type)
, refcount_(nullptr)
, q_(&pcl::oneapi::getDefaultQueue())
, pooled_(false)
{
  create(sizeBtes_arg, type);
}

pcl::oneapi::DeviceMemory::~DeviceMemory() { release(); }

pcl::oneapi::DeviceMemory::DeviceMemory(const DeviceMemory& other_arg)
: data_(other_arg.data_)
, sizeBytes_(other_arg.sizeBytes_)
, type_(other_arg.type_)
, refcount_(other_arg.refcount_)
, q_(other_arg.q_)
, pooled_(other_arg.pooled_)
{
  if (refcount_)
    refcount_->fetch_add(1);
}

pcl::oneapi::DeviceMemory&
pcl::oneapi::DeviceMemory::operator=(const pcl::oneapi::DeviceMemory& other_arg)
{
  if (this != &other_arg) {
    if (other_arg.refcount_)
      other_arg.refcount_->fetch_add(1);
    release();

    data_ = other_arg.data_;
    sizeBytes_ = other_arg.sizeBytes_;
    type_ = other_arg.type_;
    refcount_ = other_arg.refcount_;
    q_ = other_arg.q_;
    pooled_ = other_arg.pooled_;
  }
  return *this;
}

void
pcl::oneapi::DeviceMemory::create_(std::size_t sizeBytes, MemoryType type)
{
  switch (type) {
  case DEVICE_MEMORY:
    pooled_ = q_ == &pcl::oneapi::getDefaultQueue();
    if (pooled_) {
      memoryManagerDevice->InitializeQueue(-1);
      memoryManagerDevice->GetMemory(&data_, sizeBytes);
    }
    else {
      data_ = sycl::malloc_device(sizeBytes, *q_);
    }
    refcount_ = new std::atomic<int>(1);
    break;
  case SHARED_MEMORY:
    pooled_ = q_ == &pcl::oneapi::getDefaultQueue();
    if (pooled_) {
      memoryManagerShared->InitializeQueue(-1);
      memoryManagerShared->GetMemory(&data_, sizeBytes);
    }
    else {
      data_ = sycl::malloc_shared(sizeBytes, *q_);
    }
    refcount_ = new std::atomic<int>(1);
    break;
  case HOST_MEMORY:
    data_ = sycl::malloc_host(sizeBytes, *q_);
    refcount_ = new std::atomic<int>(1);
    pooled_ = false;
    break;
  default:
    break;
  }
}

void
pcl::oneapi::DeviceMemory::create(std::size_t sizeBytes_arg)
{
  if (sizeBytes_arg == sizeBytes_)
    return;

  if (data_)
    release();

  sizeBytes_ = sizeBytes_arg;

  create_(sizeBytes_, type_);
}

void
pcl::oneapi::DeviceMemory::create(std::size_t sizeBytes_arg, sycl::queue* q)
{
  if (sizeBytes_arg == sizeBytes_)
    return;

  if (data_)
    release();

  sizeBytes_ = sizeBytes_arg;

  q_ = q ? q : &pcl::oneapi::getDefaultQueue();

  create_(sizeBytes_, type_);
}

void
pcl::oneapi::DeviceMemory::create(std::size_t sizeBytes_arg, MemoryType type)
{
  if (sizeBytes_ == sizeBytes_arg)
    return;

  if (data_)
    release();

  sizeBytes_ = sizeBytes_arg;
  type_ = type;

  create_(sizeBytes_, type);
}

void
pcl::oneapi::DeviceMemory::create(std::size_t sizeBytes_arg,
                                  MemoryType type,
                                  sycl::queue* q)
{
  if (sizeBytes_ == sizeBytes_arg)
    return;

  if (data_)
    release();

  sizeBytes_ = sizeBytes_arg;
  type_ = type;
  q_ = q ? q : &pcl::oneapi::getDefaultQueue();

  create_(sizeBytes_, type);
}

void
pcl::oneapi::DeviceMemory::adopt(void* data, std::size_t sizeBytes, sycl::queue& queue)
{
  if (data_)
    release();

  data_ = data;
  sizeBytes_ = sizeBytes;
  q_ = &queue;
  refcount_ = nullptr;
  pooled_ = false;
}

void
pcl::oneapi::DeviceMemory::resize(std::size_t sizeBytes_arg)
{
  if (sizeBytes_arg <= sizeBytes_) {
    sizeBytes_ = sizeBytes_arg;
  }
  else {
    create(sizeBytes_arg, type_, q_);
  }
}

void
pcl::oneapi::DeviceMemory::copyTo(DeviceMemory& other) const
{
  if (empty())
    other.release();
  else {
    other.create(sizeBytes_, type_, q_);
    q_->memcpy(other.data_, data_, sizeBytes_).wait_and_throw();
  }
}

void
pcl::oneapi::DeviceMemory::release()
{
  if (refcount_ && refcount_->fetch_sub(1) == 1) {
    delete refcount_;

    switch (type_) {
    case DEVICE_MEMORY:
      if (pooled_)
        memoryManagerDevice->ReleaseMemory(data_);
      else
        sycl::free(data_, *q_);
      break;
    case SHARED_MEMORY:
      if (pooled_)
        memoryManagerShared->ReleaseMemory(data_);
      else
        sycl::free(data_, *q_);
      break;
    case HOST_MEMORY:
      sycl::free(data_, *q_);
      break;
    default:
      break;
    }
  }
  data_ = nullptr;
  sizeBytes_ = 0;
  refcount_ = nullptr;
  pooled_ = false;
}

void
pcl::oneapi::DeviceMemory::clear()
{
  release();
}

void
pcl::oneapi::DeviceMemory::upload(const void* host_ptr_arg, std::size_t sizeBytes_arg)
{
  create(sizeBytes_arg);

  q_->memcpy(data_, host_ptr_arg, sizeBytes_).wait_and_throw();
}

bool
pcl::oneapi::DeviceMemory::upload(const void* host_ptr_arg,
                                  std::size_t device_begin_byte_offset,
                                  std::size_t num_bytes)
{
  if (device_begin_byte_offset + num_bytes > sizeBytes_) {
    return false;
  }
  void* begin = static_cast<char*>(data_) + device_begin_byte_offset;

  q_->memcpy(begin, host_ptr_arg, num_bytes).wait_and_throw();

  return true;
}

void
pcl::oneapi::DeviceMemory::download(void* host_ptr_arg) const
{
  q_->memcpy(host_ptr_arg, data_, sizeBytes_).wait_and_throw();
}

bool
pcl::oneapi::DeviceMemory::download(void* host_ptr_arg,
                                    std::size_t device_begin_byte_offset,
                                    std::size_t num_bytes) const
{
  if (device_begin_byte_offset + num_bytes > sizeBytes_) {
    return false;
  }
  const void* begin = static_cast<char*>(data_) + device_begin_byte_offset;

  q_->memcpy(host_ptr_arg, begin, num_bytes).wait_and_throw();

  return true;
}

void
pcl::oneapi::DeviceMemory::swap(DeviceMemory& other_arg)
{
  std::swap(data_, other_arg.data_);
  std::swap(sizeBytes_, other_arg.sizeBytes_);
  std::swap(type_, other_arg.type_);
  std::swap(refcount_, other_arg.refcount_);
  std::swap(q_, other_arg.q_);
  std::swap(pooled_, other_arg.pooled_);
}

bool
pcl::oneapi::DeviceMemory::empty() const
{
  return !data_;
}

std::size_t
pcl::oneapi::DeviceMemory::sizeBytes() const
{
  return sizeBytes_;
}

sycl::queue&
pcl::oneapi::DeviceMemory::getQueue() const
{
  return *q_;
}

////////////////////////    DeviceArray2D    /////////////////////////////

pcl::oneapi::DeviceMemory2D::DeviceMemory2D()
: data_(nullptr)
, step_(0)
, colsBytes_(0)
, rows_(0)
, type_(SHARED_MEMORY)
, refcount_(nullptr)
, q_(&pcl::oneapi::getDefaultQueue())
{}

pcl::oneapi::DeviceMemory2D::DeviceMemory2D(int rows_arg, int colsBytes_arg)
: data_(nullptr)
, step_(0)
, colsBytes_(0)
, rows_(0)
, type_(SHARED_MEMORY)
, refcount_(nullptr)
, q_(&pcl::oneapi::getDefaultQueue())
{
  create(rows_arg, colsBytes_arg);
}

pcl::oneapi::DeviceMemory2D::DeviceMemory2D(int rows_arg,
                                            int colsBytes_arg,
                                            sycl::queue* q)
: data_(nullptr)
, step_(0)
, colsBytes_(0)
, rows_(0)
, type_(SHARED_MEMORY)
, refcount_(nullptr)
, q_(q ? q : &pcl::oneapi::getDefaultQueue())
{
  create(rows_arg, colsBytes_arg);
}

pcl::oneapi::DeviceMemory2D::DeviceMemory2D(int rows_arg,
                                            int colsBytes_arg,
                                            void* data_arg,
                                            std::size_t step_arg)
: data_(data_arg)
, step_(step_arg)
, colsBytes_(colsBytes_arg)
, rows_(rows_arg)
, type_(SHARED_MEMORY)
, refcount_(nullptr)
, q_(&pcl::oneapi::getDefaultQueue())
{}

pcl::oneapi::DeviceMemory2D::~DeviceMemory2D() { release(); }

pcl::oneapi::DeviceMemory2D::DeviceMemory2D(const DeviceMemory2D& other_arg)
: data_(other_arg.data_)
, step_(other_arg.step_)
, colsBytes_(other_arg.colsBytes_)
, rows_(other_arg.rows_)
, type_(other_arg.type_)
, refcount_(other_arg.refcount_)
, q_(other_arg.q_)
{
  if (refcount_)
    refcount_->fetch_add(1);
}

pcl::oneapi::DeviceMemory2D&
pcl::oneapi::DeviceMemory2D::operator=(const pcl::oneapi::DeviceMemory2D& other_arg)
{
  if (this != &other_arg) {
    if (other_arg.refcount_)
      other_arg.refcount_->fetch_add(1);
    release();

    colsBytes_ = other_arg.colsBytes_;
    rows_ = other_arg.rows_;
    data_ = other_arg.data_;
    step_ = other_arg.step_;
    type_ = other_arg.type_;
    refcount_ = other_arg.refcount_;
    q_ = other_arg.q_;
  }
  return *this;
}

#define STEP_DEFAULT_ALIGN(x) (((x) + 31) & ~(0x1f))
void
pcl::oneapi::DeviceMemory2D::create_(std::size_t& step,
                                     int cols,
                                     int rows,
                                     MemoryType type)
{
  step = cols;
  auto size = rows * step;

  switch (type) {
  case DEVICE_MEMORY:
    data_ = sycl::malloc_device(size, *q_);
    refcount_ = new std::atomic<int>(1);
    break;
  case SHARED_MEMORY:
    data_ = sycl::malloc_shared(size, *q_);
    refcount_ = new std::atomic<int>(1);
    break;
  case HOST_MEMORY:
    data_ = sycl::malloc_host(size, *q_);
    refcount_ = new std::atomic<int>(1);
    break;
  default:
    break;
  }
}

void
pcl::oneapi::DeviceMemory2D::create(int rows_arg, int colsBytes_arg)
{
  if (colsBytes_ == colsBytes_arg && rows_ == rows_arg)
    return;

  if (rows_arg > 0 && colsBytes_arg > 0) {
    if (data_)
      release();

    colsBytes_ = colsBytes_arg;
    rows_ = rows_arg;

    create_(step_, colsBytes_, rows_, type_);
  }
}

void
pcl::oneapi::DeviceMemory2D::create(int rows_arg,
                                    int colsBytes_arg,
                                    std::size_t step_arg)
{
  if (colsBytes_ == colsBytes_arg && rows_ == rows_arg)
    return;

  if (rows_arg > 0 && colsBytes_arg > 0) {
    if (data_)
      release();

    step_ = step_arg;
    colsBytes_ = colsBytes_arg;
    rows_ = rows_arg;

    create_(step_, colsBytes_, rows_, type_);
  }
}

void
pcl::oneapi::DeviceMemory2D::create(int rows_arg, int colsBytes_arg, MemoryType type)
{
  if (colsBytes_ == colsBytes_arg && rows_ == rows_arg)
    return;

  if (rows_arg > 0 && colsBytes_arg > 0) {
    if (data_)
      release();

    colsBytes_ = colsBytes_arg;
    rows_ = rows_arg;
    type_ = type;

    create_(step_, colsBytes_, rows_, type);
  }
}

void
pcl::oneapi::DeviceMemory2D::create(int rows_arg, int colsBytes_arg, sycl::queue* q)
{
  sycl::queue* queue = q ? q : &pcl::oneapi::getDefaultQueue();
  if (q_ != queue && data_)
    release();
  q_ = queue;
  create(rows_arg, colsBytes_arg);
}

void
pcl::oneapi::DeviceMemory2D::create(int rows_arg,
                                    int colsBytes_arg,
                                    MemoryType type,
                                    sycl::queue* q)
{
  sycl::queue* queue = q ? q : &pcl::oneapi::getDefaultQueue();
  if (q_ != queue && data_)
    release();
  q_ = queue;
  create(rows_arg, colsBytes_arg, type);
}

void
pcl::oneapi::DeviceMemory2D::release()
{
  if (refcount_ && refcount_->fetch_sub(1) == 1) {
    delete refcount_;

    sycl::free(data_, *q_);
  }

  colsBytes_ = 0;
  rows_ = 0;
  step_ = 0;
  data_ = nullptr;
  refcount_ = nullptr;
}

void
pcl::oneapi::DeviceMemory2D::copyTo(DeviceMemory2D& other)
{
  if (empty())
    other.release();
  else {
    other.create(rows_, colsBytes_, type_, q_);

    for (int row = 0; row < rows_; ++row) {
      auto* destination = static_cast<char*>(other.data_) + row * other.step_;
      const auto* source = static_cast<const char*>(data_) + row * step_;
      q_->memcpy(destination, source, colsBytes_).wait();
    }
  }
}

void
pcl::oneapi::DeviceMemory2D::upload(const void* host_ptr_arg,
                                    std::size_t host_step_arg,
                                    int rows_arg,
                                    int colsBytes_arg)
{
  create(rows_arg, colsBytes_arg);

  const auto* source = static_cast<const char*>(host_ptr_arg);
  auto* destination = static_cast<char*>(data_);
  for (int row = 0; row < rows_; ++row)
    q_->memcpy(destination + row * step_, source + row * host_step_arg, colsBytes_)
        .wait_and_throw();
}

void
pcl::oneapi::DeviceMemory2D::download(void* host_ptr_arg, std::size_t host_step_arg)
{
  auto* destination = static_cast<char*>(host_ptr_arg);
  const auto* source = static_cast<const char*>(data_);
  for (int row = 0; row < rows_; ++row)
    q_->memcpy(destination + row * host_step_arg, source + row * step_, colsBytes_)
        .wait_and_throw();
}
void
pcl::oneapi::DeviceMemory2D::swap(DeviceMemory2D& other_arg)
{
  std::swap(data_, other_arg.data_);
  std::swap(step_, other_arg.step_);

  std::swap(colsBytes_, other_arg.colsBytes_);
  std::swap(rows_, other_arg.rows_);
  std::swap(type_, other_arg.type_);
  std::swap(refcount_, other_arg.refcount_);
  std::swap(q_, other_arg.q_);
}

bool
pcl::oneapi::DeviceMemory2D::empty() const
{
  return !data_;
}

int
pcl::oneapi::DeviceMemory2D::colsBytes() const
{
  return colsBytes_;
}

int
pcl::oneapi::DeviceMemory2D::rows() const
{
  return rows_;
}

std::size_t
pcl::oneapi::DeviceMemory2D::step() const
{
  return step_;
}

sycl::queue&
pcl::oneapi::DeviceMemory2D::getQueue() const
{
  return *q_;
}
