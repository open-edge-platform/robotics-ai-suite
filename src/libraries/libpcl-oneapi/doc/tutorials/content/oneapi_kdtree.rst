.. _oneapi_kdtree:

KdTree search using oneapi KdTree FLANN
---------------------------------------------------------------------

Oneapi KdTree is similar to pcl::KdTreeFLANN except oneapi kdtree is able to search entire point
cloud in single call while pcl::KdTreeFLANN perform search for one point at a time.  Oneapi version
return two-dimensional vector of indices and distances for entire point cloud search.  Both
nearestKSearch and radiusSearch are supported.

Oneapi includes additional higher performance fixed radius search which perform radius search from hash table.
Unlike pcl::KdTreeFLANN radius search which supports to search different radius value once a Kdtree
has built, fixed radius search need to specific a radius to build the hash table.  The hash table
only able to search for a fixed radius.  Time to build a fixed radius hash table is much shorter
than FLANN kdtree.  Another different is only FLANN kdtree supports return K elements from radius search but
fixed radius search always return all elements.  For the same radius value, both FLANN and fixed
radius search result should match.


This document will not describe KdTree in detail, and please refer to original :ref:`kdtree_search` for more detail KdTree.


The code:
--------------

Create a file, let's say, ``oneapi_kdtree.cpp`` and place the following inside it:

.. literalinclude:: sources/oneapi/kdtree/oneapi_kdtree.cpp
   :language: cpp
   :linenos:


The explanation
---------------

Compare to original version, oneapi version requires to use oneapi kdtree header.

.. literalinclude:: sources/oneapi/kdtree/oneapi_kdtree.cpp
   :language: cpp
   :lines: 1

The following code first seeds rand() with the system time and then creates and fills a PointCloud with random data.  We will create another a set of search point with random coordinates as well.  In here, we want to search 3 coordinates using single call.

.. literalinclude:: sources/oneapi/kdtree/oneapi_kdtree.cpp
   :language: cpp
   :lines: 10-40

This next bit of code creates our kdtree object and sets our randomly created cloud as the input.

.. literalinclude:: sources/oneapi/kdtree/oneapi_kdtree.cpp
   :language: cpp
   :lines: 42-43

Now we create an integer (and set it equal to 5) and two two-dimensional vectors for storing our K nearest neighbors from the search.

.. literalinclude:: sources/oneapi/kdtree/oneapi_kdtree.cpp
   :language: cpp
   :lines: 45-51

Assuming that our KdTree returns more than 0 closest neighbors it then prints out the locations of all 5 closest neighbors to our random “searchPoints” which have been stored in our previously created vectors.

.. literalinclude:: sources/oneapi/kdtree/oneapi_kdtree.cpp
   :language: cpp
   :lines: 53-65

Now our code demonstrates finding all neighbors to our given “searchPoints” with a given radius. It again creates 2 vectors for storing information about our neighbors.

.. literalinclude:: sources/oneapi/kdtree/oneapi_kdtree.cpp
   :language: cpp
   :lines: 67-73

Again, like before if our KdTree returns more than 0 neighbors within the specified radius it prints out the coordinates of these points which have been stored in our vectors.

.. literalinclude:: sources/oneapi/kdtree/oneapi_kdtree.cpp
   :language: cpp
   :lines: 75-87

We provide another fixed radius search method through hash table.  As this is fixed radius search, need to provide the radius to build the table.

.. literalinclude:: sources/oneapi/kdtree/oneapi_kdtree.cpp
   :language: cpp
   :lines: 89-96

Fixed radius search returns one dimension vector for both indices and squared distances for the neighbors. To correctly access for respective "searchPoints", use the return splits vector.  The example below show how to access for each "searchPoints".

.. literalinclude:: sources/oneapi/kdtree/oneapi_kdtree.cpp
   :language: cpp
   :lines: 98-117


Compiling and running the program
---------------------------------

Add the following lines to your CMakeLists.txt file:

.. literalinclude:: sources/oneapi/kdtree/CMakeLists.txt
   :language: cmake
   :linenos:

Source the oneAPI environment::

  $ source /opt/intel/oneapi/setvars.sh

Build the code::

  $ mkdir build && cd build
  $ cmake ../
  $ make -j

After you have made the executable, you can run it. Simply do::

  $ ./oneapi_kdtree

Once you have run it you should see something similar to this::

  K=5 neighbors from (911.933,321.699,128.681)
    870.884 350.103 160.644 (squared distance: 3513.43)
    856.565 374.562 132.514 (squared distance: 5874.84)
    960.284 267.917 173.756 (squared distance: 7262)
    987.681 359.434 104.805 (squared distance: 7731.77)
    929.787 396.96 84.1415 (squared distance: 7966.85)
  K=5 neighbors from (39.0119,923.789,113.278)
    36.4024 943.423 84.1814 (squared distance: 1238.91)
    68.2891 927.112 150.885 (squared distance: 2282.5)
    79.0735 887.262 63.1519 (squared distance: 5451.72)
    119.306 1021.4 127.402 (squared distance: 16175.4)
    116.103 800.647 145.881 (squared distance: 22169.9)
  K=5 neighbors from (542.853,566.777,4.23339)
    481.511 597.7 27.2575 (squared distance: 5249.24)
    570.652 585.804 69.9711 (squared distance: 5456.25)
    574.454 498.665 37.4542 (squared distance: 6741.42)
    569.49 480.913 6.70625 (squared distance: 8088.2)
    649.963 597.5 25.601 (squared distance: 12872.9)
  Kdtree Radius Search Radius=100 neighbors from (911.933,321.699,128.681)
    870.884 350.103 160.644 (squared distance: 3513.43)
    856.565 374.562 132.514 (squared distance: 5874.84)
    960.284 267.917 173.756 (squared distance: 7262)
    987.681 359.434 104.805 (squared distance: 7731.77)
    929.787 396.96 84.1415 (squared distance: 7966.85)
    967.947 352.763 64.8979 (squared distance: 8170.85)
    974.103 248.606 116.676 (squared distance: 9351.69)
    842.968 389.302 109.632 (squared distance: 9689.34)
  Kdtree Radius Search Radius=100 neighbors from (39.0119,923.789,113.278)
    36.4024 943.423 84.1814 (squared distance: 1238.91)
    68.2891 927.112 150.885 (squared distance: 2282.5)
    79.0735 887.262 63.1519 (squared distance: 5451.72)
  Kdtree Radius Search Radius=100 neighbors from (542.853,566.777,4.23339)
    481.511 597.7 27.2575 (squared distance: 5249.24)
    570.652 585.804 69.9711 (squared distance: 5456.25)
    574.454 498.665 37.4542 (squared distance: 6741.42)
    569.49 480.913 6.70625 (squared distance: 8088.2)
  Fixed Radius Search Radius=100 neighbors from (911.933,321.699,128.681)
    870.884 350.103 160.644 (squared distance: 3513.43)
    856.565 374.562 132.514 (squared distance: 5874.84)
    960.284 267.917 173.756 (squared distance: 7262)
    987.681 359.434 104.805 (squared distance: 7731.77)
    929.787 396.96 84.1415 (squared distance: 7966.85)
    967.947 352.763 64.8979 (squared distance: 8170.85)
    974.103 248.606 116.676 (squared distance: 9351.69)
    842.968 389.302 109.632 (squared distance: 9689.34)
  Fixed Radius Search Radius=100 neighbors from (39.0119,923.789,113.278)
    36.4024 943.423 84.1814 (squared distance: 1238.91)
    68.2891 927.112 150.885 (squared distance: 2282.49)
    79.0735 887.262 63.1519 (squared distance: 5451.72)
  Fixed Radius Search Radius=100 neighbors from (542.853,566.777,4.23339)
    481.511 597.7 27.2575 (squared distance: 5249.24)
    570.652 585.804 69.9711 (squared distance: 5456.25)
    574.454 498.665 37.4542 (squared distance: 6741.42)
    569.49 480.913 6.70625 (squared distance: 8088.2)
