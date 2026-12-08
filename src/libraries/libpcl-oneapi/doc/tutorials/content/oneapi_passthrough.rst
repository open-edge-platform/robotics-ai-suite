.. _oneapi_passthrough:

Filtering a point clouds using a PassThrough filter
----------------------------------------------------

In this tutorial we will learn how to perform passthrough filtering.


The code:
--------------

First, download the dataset `using_kinfu_large_scale_output.pcd
<https://github.com/PointCloudLibrary/data/tree/master/tutorials/kinfu_large_scale/using_kinfu_large_scale_output.pcd>`_
and save it somewhere to disk.

Then, create a file, let's say, ``oneapi_passthrough.cpp`` and place the following inside it:

.. literalinclude:: sources/oneapi/passthrough/oneapi_passthrough.cpp
   :language: cpp
   :linenos:


The explanation
---------------

Now, let's explain the code in detail.

We first load the example PCD into a PointCloud<PointXYZ>.

.. literalinclude:: sources/oneapi/passthrough/oneapi_passthrough.cpp
   :language: cpp
   :lines: 12-19

Then prepare output buffer for filtered result.

.. literalinclude:: sources/oneapi/passthrough/oneapi_passthrough.cpp
   :language: cpp
   :lines: 21-22

Next starts to compute the result.

.. literalinclude:: sources/oneapi/passthrough/oneapi_passthrough.cpp
   :language: cpp
   :lines: 24-29

Result(output log).

.. literalinclude:: sources/oneapi/passthrough/oneapi_passthrough.cpp
   :language: cpp
   :lines: 32-33

Compiling and running the program
---------------------------------

Add the following lines to your CMakeLists.txt file:

.. literalinclude:: sources/oneapi/passthrough/CMakeLists.txt
   :language: cmake
   :linenos:

Source the oneAPI environment::

  $ source /opt/intel/oneapi/setvars.sh

Build the code::

  $ mkdir build && cd build
  $ cmake ../
  $ make -j

After you have made the executable, you can run it. Simply do::

  $ ./oneapi_passthrough

You will see something similar to::

   [oneapi passthrough] PointCloud before filtering: 993419
   [oneapi passthrough] PointCloud after filtering: 328598

