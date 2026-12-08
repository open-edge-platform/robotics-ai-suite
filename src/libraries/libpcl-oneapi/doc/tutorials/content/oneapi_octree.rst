.. _oneapi_octree_search:

Spatial Partitioning and Search Operations with Octrees
-------------------------------------------------------

An octree is a tree data structure in which each internal node has exactly eight children. Octrees are most often used to partition a three-dimensional space by recursively subdividing it into eight octants. Octrees are the three-dimensional analog of quadtrees. The word is derived from oct (Greek root meaning "eight") + tree. Octrees are often used in 3D graphics and 3D game engines.
In this tutorial we will learn how to use the octree for spatial partitioning and neighbor search within pointcloud data. We will explain how to perform "Neighbors within Radius Search", "Approximate Nearest Neighbor (ANN) Search" and "K-Nearest Neighbors (KNN) Search".


The code:
--------------
First, create a file, let's say, ``oneapi_octree_search.cpp`` and place the following inside it:

.. literalinclude:: sources/oneapi/octree/oneapi_octree_search.cpp
   :language: cpp
   :linenos:


The explanation
---------------

Now, let's take a look at the code in detail.

We first generate point cloud data, queries, radiuses, indices with random number.

.. literalinclude:: sources/oneapi/octree/oneapi_octree_search.cpp
   :language: cpp
   :lines: 31-55


Then we create and build the oneAPI point cloud, upload the queries and radiuses to oneAPI device.

.. literalinclude:: sources/oneapi/octree/oneapi_octree_search.cpp
   :language: cpp
   :lines: 57-70

Then we create output buffers where we can download output from oneAPI device.

.. literalinclude:: sources/oneapi/octree/oneapi_octree_search.cpp
   :language: cpp
   :lines: 72-79

The fist radius search method used here is "search with shared radius". It means all queries use the same radius to find the neighbors.

.. literalinclude:: sources/oneapi/octree/oneapi_octree_search.cpp
   :language: cpp
   :lines: 81-85

The second radius search method used here is "search with individual radius". It means every query uses its specific radius to find the neighbors.

.. literalinclude:: sources/oneapi/octree/oneapi_octree_search.cpp
   :language: cpp
   :lines: 84-85

The third radius search method used here is "search with shared radius using indices". It means all queries use the same radius and we use indcies to specify the queries.

.. literalinclude:: sources/oneapi/octree/oneapi_octree_search.cpp
   :language: cpp
   :lines: 87-91

Then we perform ANN search.

.. literalinclude:: sources/oneapi/octree/oneapi_octree_search.cpp
   :language: cpp
   :lines: 93-96

Then we perform KNN search.

.. literalinclude:: sources/oneapi/octree/oneapi_octree_search.cpp
   :language: cpp
   :lines: 98-101

After the search, we can download the result from oneAPI device. The size vector contains the size of found neighbors for each query. The downloaded_buffer vector contains the index of all the found neighbors for each query.

.. literalinclude:: sources/oneapi/octree/oneapi_octree_search.cpp
   :language: cpp
   :lines: 103-114

Print out the query, radius, and found neighbors to verify the result is correct.

.. literalinclude:: sources/oneapi/octree/oneapi_octree_search.cpp
   :language: cpp
   :lines: 116-172
   
Compiling and running the program
---------------------------------

Add the following lines to your CMakeLists.txt file:

.. literalinclude:: sources/oneapi/octree/CMakeLists.txt
   :language: cmake
   :linenos:

Source the oneAPI environment::

  $ source /opt/intel/oneapi/setvars.sh

Build the code::

  $ mkdir build && cd build
  $ cmake ../ 
  $ make -j

After you have made the executable, you can run it. Simply do::

  $ ./oneapi_octree_search

You will see something similar to::

    Neighbors within shared radius search at (671.675 733.78 466.178) with radius=34.1333
        660.296 725.957 439.677 (distance: 29.8829)
        665.768 721.884 442.919 (distance: 26.7846)
        683.988 714.608 445.164 (distance: 30.9962)
        677.927 725.08 446.531 (distance: 22.3788)
        695.066 723.509 445.762 (distance: 32.7028)
    Neighbors within individual radius search at (671.675 733.78 466.178) with radius=19.3623
        672.71 736.679 447.835 (distance: 18.6)
        664.46 731.504 452.074 (distance: 16.0048)
        671.238 725.881 461.408 (distance: 9.23819)
        667.707 718.527 466.622 (distance: 15.7669)
        654.552 733.636 467.795 (distance: 17.1993)
    Neighbors within indices radius search at (671.675 733.78 466.178) with radius=34.1333
        660.296 725.957 439.677 (distance: 29.8829)
        665.768 721.884 442.919 (distance: 26.7846)
        683.988 714.608 445.164 (distance: 30.9962)
        677.927 725.08 446.531 (distance: 22.3788)
        695.066 723.509 445.762 (distance: 32.7028)
    Approximate nearest neighbor at (671.675 733.78 466.178)
        668.259 730.64 465.101 (distance: 4.76329)
    K-nearest neighbors (k = 5) at (671.675 733.78 466.178)
        676.614 728.005 464.148 (distance: 7.86563)
        671.238 725.881 461.408 (distance: 9.23819)
        676.369 732.902 475.262 (distance: 10.263)
        665.557 739.096 463.869 (distance: 8.42724)
        668.259 730.64 465.101 (distance: 4.76329)

The radius search only finds the first 5 neighbors (as specified in max_answers), so different radius finds different points.

Conclusion
----------

The oneAPI PCL octree implementation is a powerful tools for spatial partitioning and search operation. 

