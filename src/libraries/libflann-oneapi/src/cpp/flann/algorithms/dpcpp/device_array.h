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

#pragma once

#include "device_memory.h"

#include <vector>
#include <iterator>
#include <cstddef>

namespace flann
{

template <typename T> class device_iterator;

template <typename T> class device_pointer
{
  protected:
    T *ptr;

  public:
    using value_type = T;
    using difference_type = std::make_signed<std::size_t>::type;
    using pointer = T *;
    using reference = T &;
    using const_reference = const T &;
    using iterator_category = std::random_access_iterator_tag;
    //  using is_hetero = std::false_type;         // required
    using is_passed_directly = std::true_type; // required

    device_pointer(T *p) : ptr(p) {}
    // needed for malloc_device, count is number of bytes to allocate
    device_pointer() {}
    device_pointer &operator=(const device_iterator<T> &in)
    {
        this->ptr = static_cast<device_pointer<T>>(in).ptr;
        return *this;
    }

    // include operators from base class
    device_pointer &operator++()
    {
        ++(this->ptr);
        return *this;
    }
    device_pointer &operator--()
    {
        --(this->ptr);
        return *this;
    }
    device_pointer &operator+=(difference_type forward)
    {
        this->ptr = this->ptr + forward;
        return *this;
    }
    device_pointer &operator-=(difference_type backward)
    {
        this->ptr = this->ptr - backward;
        return *this;
    }
};

template <typename T> class device_iterator : public device_pointer<T>
{
    using Base = device_pointer<T>;

  protected:
    std::size_t idx;

  public:
    using value_type = T;
    using difference_type = std::make_signed<std::size_t>::type;
    using pointer = typename Base::pointer;
    using reference = typename Base::reference;
    using iterator_category = std::random_access_iterator_tag;
    //  using is_hetero = std::false_type;         // required
    using is_passed_directly = std::true_type;                               // required
    static constexpr sycl::access_mode mode = sycl::access_mode::read_write; // required

    device_iterator() : Base(nullptr), idx(0) {}
    device_iterator(T *vec, std::size_t index) : Base(vec), idx(index) {}
    template <sycl::access_mode inMode>
    device_iterator(const device_iterator<T> &in) : Base(in.ptr), idx(in.idx)
    {
    } // required for iter_mode
    device_iterator &operator=(const device_iterator &in)
    {
        Base::operator=(in);
        idx = in.idx;
        return *this;
    }

    reference operator*() const { return *(Base::ptr + idx); }

    reference operator[](difference_type i) { return Base::ptr[idx + i]; }
    reference operator[](difference_type i) const { return Base::ptr[idx + i]; }
    device_iterator &operator++()
    {
        ++idx;
        return *this;
    }
    device_iterator &operator--()
    {
        --idx;
        return *this;
    }
    device_iterator operator++(int)
    {
        device_iterator it(*this);
        ++(*this);
        return it;
    }
    device_iterator operator--(int)
    {
        device_iterator it(*this);
        --(*this);
        return it;
    }
    device_iterator operator+(difference_type forward) const
    {
        const auto new_idx = idx + forward;
        return {Base::ptr, new_idx};
    }
    device_iterator &operator+=(difference_type forward)
    {
        idx += forward;
        return *this;
    }
    device_iterator operator-(difference_type backward) const
    {
        return {Base::ptr, idx - backward};
    }
    device_iterator &operator-=(difference_type backward)
    {
        idx -= backward;
        return *this;
    }
    friend device_iterator operator+(difference_type forward, const device_iterator &it)
    {
        return it + forward;
    }
    difference_type operator-(const device_iterator &it) const { return idx - it.idx; }

    /*
    template <typename OtherIterator>
    typename std::enable_if<internal::is_hetero_iterator<OtherIterator>::value,
                            difference_type>::type
    operator-(const OtherIterator &it) const {
      return idx - it.get_idx();
    }
    */

    bool operator==(const device_iterator &it) const { return *this - it == 0; }
    bool operator!=(const device_iterator &it) const { return !(*this == it); }
    bool operator<(const device_iterator &it) const { return *this - it < 0; }
    bool operator>(const device_iterator &it) const { return it < *this; }
    bool operator<=(const device_iterator &it) const { return !(*this > it); }
    bool operator>=(const device_iterator &it) const { return !(*this < it); }

    std::size_t get_idx() const { return idx; } // required

    device_iterator &get_buffer() { return *this; } // required

    std::size_t size() const { return idx; }
};

/*
template<typename T>
struct Iterator
{
//  using iterator_category = std::forward_iterator_tag;
using iterator_category = std::bidirectional_iterator_tag;
using value_type = T;
using pointer = value_type*;
using reference = value_type&;
using difference_type   = std::ptrdiff_t;

Iterator(T * ptr) : m_ptr(ptr) {}

T& operator*() const { return *m_ptr; }
T* operator->() { return m_ptr; }
Iterator& operator++() { m_ptr++; return *this; }
Iterator operator++(int) { Iterator tmp = *this; ++(*this); return tmp; }
Iterator& operator--() { m_ptr--; return *this; }
Iterator operator--(int) { Iterator tmp = *this; --(*this); return tmp; }
friend bool operator== (const Iterator& a, const Iterator& b) { return a.m_ptr == b.m_ptr; };
friend bool operator!= (const Iterator& a, const Iterator& b) { return a.m_ptr != b.m_ptr; };
bool operator>(const Iterator &__it) const { return __it < *this; }

Iterator operator-(difference_type __backward) const {
  return Iterator(m_ptr, __my_counter_ - __backward);
}


private:
T* m_ptr;
};
*/

//////////////////////////////////////////////////////////////////////////////
/** \brief @b DeviceArray class
 *
 * \note Typed container for GPU memory with reference counting.
 *
 * \author Anatoly Baksheev
 */
template <class T> class DeviceArray : public DeviceMemory
{
  public:
    /** \brief Element type. */
    using iterator = device_iterator<T>;
    using const_iterator = const iterator;
    using type = T;
    using reference = T &;
    //  using const_reference = const reference;
    using difference_type = typename ::std::iterator_traits<iterator>::difference_type;

    /** \brief Element size. */
    enum
    {
        elem_size = sizeof(T)
    };

    /** \brief Empty constructor. */
    DeviceArray();

    /** \brief Allocates internal buffer in GPU memory
     * \param size number of elements to allocate
     * */
    DeviceArray(std::size_t size);

    DeviceArray(std::size_t size, sycl::queue *q);

    template <class A> DeviceArray(std::size_t size, A pattern, bool wait = true);

    template <class A> DeviceArray(std::size_t size, sycl::queue *q, A pattern, bool wait = true);
    /** \brief Initializes with user allocated buffer. Reference counting is disabled in
     * this case.
     * \param ptr pointer to buffer
     * \param size elements number
     * */
    DeviceArray(T *ptr, std::size_t size);

    /** \brief Allocates internal buffer based on memory type
     * \param size number of elements to allocate
     * \param type Memory type such as shared, device, or host
     * */
    DeviceArray(std::size_t size, MemoryType type);

    /** \brief Copy constructor. Just increments reference counter. */
    DeviceArray(const DeviceArray &other);

    /** \brief Assignment operator. Just increments reference counter. */
    DeviceArray &operator=(const DeviceArray &other);

    /** \brief Allocates internal buffer in GPU memory. If internal buffer was created
     * before the function recreates it with new size. If new and old sizes are equal it
     * does nothing.
     * \param size elements number
     * */
    void create(std::size_t size);

    void create(std::size_t size, sycl::queue *q);

    /** \brief Allocates internal buffer in GPU memory. If internal buffer was created
     * before the function recreates it with new size. If new and old sizes are equal it
     * does nothing.
     * \param size elements number
     * \param type Memory type such as shared, device, or host
     * */
    void create(std::size_t size, MemoryType type);

    void create(std::size_t size, MemoryType type, sycl::queue *q);

    /** \brief Change the size without reallocate the buffer if the new size is smaller.
     * \param size elements number
     * */
    void resize(std::size_t size);

    /** \brief Decrements reference counter and releases internal buffer if needed. */
    void release();

    /** \brief Performs data copying. If destination size differs it will be reallocated.
     * \param other destination container
     * */
    void copyTo(DeviceArray &other);

    /** \brief Uploads data to internal buffer in GPU memory. It calls create() inside to
     * ensure that intenal buffer size is enough.
     * \param host_ptr pointer to buffer to upload
     * \param size elements number
     * */
    void upload(const T *host_ptr, std::size_t size);

    /** \brief Uploads data from CPU memory to internal buffer.
     * \return true if upload successful
     * \note In contrast to the other upload function, this function
     * never allocates memory.
     * \param host_ptr pointer to buffer to upload
     * \param device_begin_offset begin upload
     * \param num_elements number of elements from device_bein_offset
     * */
    bool upload(const T *host_ptr, std::size_t device_begin_offset, std::size_t num_elements);

    /** \brief Downloads data from internal buffer to CPU memory
     * \param host_ptr pointer to buffer to download
     * */
    void download(T *host_ptr);

    /** \brief Downloads data from internal buffer to CPU memory.
     * \return true if download successful
     * \param host_ptr pointer to buffer to download
     * \param device_begin_offset begin download location
     * \param num_elements number of elements from device_begin_offset
     * */
    bool download(T *host_ptr, std::size_t device_begin_offset, std::size_t num_elements);

    /** \brief Uploads data to internal buffer in GPU memory. It calls create() inside to
     * ensure that intenal buffer size is enough.
     * \param data host vector to upload from
     * */
    template <class A> void upload(const std::vector<T, A> &data);

    /** \brief Downloads data from internal buffer to CPU memory
     * \param data  host vector to download to
     * */
    template <typename A> void download(std::vector<T, A> &data);

    void clear();

    void insert(device_iterator<T> position, std::size_t n, const T &x) {};

    reference front() const { return *begin(); }

    reference front() { return *begin(); }

    reference back(void) const { return (ptr()[size() - 1]); }

    reference back(void) { return (ptr()[size() - 1]); }

    /** \brief Performs swap of data pointed with another device array.
     * \param other_arg device array to swap with
     * */
    void swap(DeviceArray &other_arg);

    /** \brief Returns pointer for internal buffer in GPU memory. */
    T *ptr();

    /** \brief Returns const pointer for internal buffer in GPU memory. */
    const T *ptr() const;

    // using DeviceMemory::ptr;

    /** \brief Returns pointer for internal buffer in GPU memory. */
    operator T *();

    /** \brief Returns const pointer for internal buffer in GPU memory. */
    operator const T *() const;

    /** \brief Returns size in elements. */
    std::size_t size() const;

    iterator begin() noexcept { return device_iterator<T>(&ptr()[0], 0); }
    iterator end() { return device_iterator<T>(&ptr()[0], size()); }

    //  Iterator<T> begin() { return Iterator<T>(ptr()[0]); }
    //  Iterator<T> end() { return Iterator<T>(&ptr()[size() - 1]); }
    //  Iterator<T> end() { return Iterator<T>(ptr()[0], size()); }

    //  using reverse_iterator = std::reverse_iterator<Iterator<T>>;

    //  reverse_iterator rbegin() {
    //      return reverse_iterator(end());
    //  }
};

///////////////////////////////////////////////////////////////////////////////
/** \brief @b DeviceArray2D class
 *
 * \note Typed container for pitched GPU memory with reference counting.
 *
 * \author Anatoly Baksheev
 */
template <class T> class DeviceArray2D : public DeviceMemory2D
{
  public:
    /** \brief Element type. */
    using type = T;

    /** \brief Element size. */
    enum
    {
        elem_size = sizeof(T)
    };

    /** \brief Empty constructor. */
    DeviceArray2D();

    /** \brief Allocates internal buffer in GPU memory
     * \param rows number of rows to allocate
     * \param cols number of elements in each row
     * */
    DeviceArray2D(int rows, int cols);

    /** \brief Initializes with user allocated buffer. Reference counting is disabled in
     * this case.
     * \param rows number of rows
     * \param cols number of elements in each row
     * \param data pointer to buffer
     * \param stepBytes stride between two consecutive rows in bytes
     * */
    DeviceArray2D(int rows, int cols, void *data, std::size_t stepBytes);

    /** \brief Copy constructor. Just increments reference counter. */
    DeviceArray2D(const DeviceArray2D &other);

    /** \brief Assignment operator. Just increments reference counter. */
    DeviceArray2D &operator=(const DeviceArray2D &other);

    /** \brief Allocates internal buffer in GPU memory. If internal buffer was created
     * before the function recreates it with new size. If new and old sizes are equal it
     * does nothing.
     * \param rows number of rows to allocate
     * \param cols number of elements in each row
     * */
    void create(int rows, int cols);

    /** \brief Allocates internal buffer in GPU memory. If internal buffer was created
     * before the function recreates it with new size. If new and old sizes are equal it
     * does nothing.
     * \param rows number of rows to allocate
     * \param cols number of elements in each row
     * \param type Memory type such as shared, device, or host
     * */
    void create(int rows, int cols, MemoryType type);

    /** \brief Decrements reference counter and releases internal buffer if needed. */
    void release();

    /** \brief Performs data copying. If destination size differs it will be reallocated.
     * \param other destination container
     * */
    void copyTo(DeviceArray2D &other);

    /** \brief Uploads data to internal buffer in GPU memory. It calls create() inside to
     * ensure that intenal buffer size is enough.
     * \param host_ptr pointer to host buffer to upload
     * \param host_step stride between two consecutive rows in bytes for host buffer
     * \param rows number of rows to upload
     * \param cols number of elements in each row
     * */
    void upload(const void *host_ptr, std::size_t host_step, int rows, int cols);

    /** \brief Downloads data from internal buffer to CPU memory. User is responsible for
     * correct host buffer size.
     * \param host_ptr pointer to host buffer to download
     * \param host_step stride between two consecutive rows in bytes for host buffer
     * */
    void download(void *host_ptr, std::size_t host_step);

    /** \brief Performs swap of data pointed with another device array.
     * \param other_arg device array to swap with
     * */
    void swap(DeviceArray2D &other_arg);

    /** \brief Uploads data to internal buffer in GPU memory. It calls create() inside to
     * ensure that intenal buffer size is enough.
     * \param data host vector to upload from
     * \param cols stride in elements between two consecutive rows for host buffer
     * */
    template <class A> void upload(const std::vector<T, A> &data, int cols);

    /** \brief Downloads data from internal buffer to CPU memory
     * \param data host vector to download to
     * \param cols Output stride in elements between two consecutive rows for host vector.
     * */
    template <class A> void download(std::vector<T, A> &data, int &cols);

    /** \brief Returns pointer to given row in internal buffer.
     * \param y row index
     * */
    T *ptr() const;

    /** \brief Returns pointer to given row in internal buffer.
     * \param y row index
     * */
    T *ptr(int y = 0);

    /** \brief Returns const pointer to given row in internal buffer.
     * \param y row index
     * */
    const T *ptr(int y = 0) const;

    /**
     * Operator that returns a (pointer to a) row of the data.
     */
    const T *operator[](size_t index) const;

    // using DeviceMemory2D::ptr;

    /** \brief Returns pointer for internal buffer in GPU memory. */
    operator T *();

    /** \brief Returns const pointer for internal buffer in GPU memory. */
    operator const T *() const;

    /** \brief Returns number of elements in each row. */
    int cols() const;

    /** \brief Returns number of rows. */
    int rows() const;

    /** \brief Returns step in elements. */
    std::size_t elem_step() const;
};

} // namespace flann

#include "device_array.hpp"
