.. _greedy_triangulation_openmp:

Fast triangulation of unordered point clouds (OpenMP version)
-------------------------------------------------------------

This tutorial explains how to run a greedy surface triangulation algorithm (OpenMP version) on a
PointCloud with normals, to obtain a triangle mesh based on projections of the
local neighborhoods. The OpenMP version will break point cloud into multiple segments and call
original version of greedy surface triangulation based on the segments count.  By running the
segments independently and concurrently, there will be disjoint between each segments.  To overcome
the disjoint issue, additional overlap segments will be created to go through greedy surface
triangulation and combine with other processed segments.

Please note the output of OpenMP version may differ from serial version of greedy projection
triangulation.  

Background: algorithm and parameters
------------------------------------

Refer to original :ref:`greedy_triangulation` for more detail original greedy triangulation
parameters.  All greedy triangulation parameters are supported except getPointStates(),
getPartIDs(), getSFN() and getFFN().

Additional parameters are defined to provide control segments and overlap.

* *setNumberofThreads(unsigned)* controls how many segments are created out of input point cloud.
  Each segment size is using point cloud (maximum x - minimum x)/number of thread and all segment size is equal.
  Each segment will send to a CPU thread/core.  It is recommended to get number of thread/cores from omp_get_max_threads().

* *setBlockOverlapPercentage(double)* controls how wide to create the overlap region among two
  segments.  The overlap region is this parameter percentage multiply the size of segment.  If there
  is still gap between segments, can overcome by increase the overlap percentage.

* *setRemoveDuplicateMesh(bool)* controls whether to clean up the duplicate point cloud and polygons
  after combining all the segments output from GP3.


The code
--------


First, create a file, let's say, ``greedy_projection.cpp`` in your favorite
editor, and place the following code inside it:

.. literalinclude:: sources/oneapi/greedy_projection/greedy_projection.cpp
   :language: cpp
   :linenos:

The input file you can find at pcl/test/bun0.pcd

The explanation
---------------
Now, let's break down the code piece by piece.

.. literalinclude:: sources/oneapi/greedy_projection/greedy_projection.cpp
   :language: cpp
   :lines: 11-15

as the example PCD has only XYZ coordinates, we load it into a
PointCloud<PointXYZ>.

.. literalinclude:: sources/oneapi/greedy_projection/greedy_projection.cpp
   :language: cpp
   :lines: 17-26


the method requires normals, so they are estimated using the standard method
from PCL.

.. literalinclude:: sources/oneapi/greedy_projection/greedy_projection.cpp
   :language: cpp
   :lines: 28-31

Since coordinates and normals need to be in the same PointCloud, we create a PointNormal type point cloud.

.. literalinclude:: sources/oneapi/greedy_projection/greedy_projection.cpp
   :language: cpp
   :lines: 33-39

The above lines deal with the initialization of the required objects.  OpenMP version need to
include <pcl/oneapi/surface_omp/gp3.h> and declare by append "OMP" to original class.

.. literalinclude:: sources/oneapi/greedy_projection/greedy_projection.cpp
   :language: cpp
   :lines: 41-54

The above lines set the parameters, as explained above.

.. literalinclude:: sources/oneapi/greedy_projection/greedy_projection.cpp
   :language: cpp
   :lines: 57-59

The lines above set the input objects and perform the actual triangulation.

Compiling and running the program
---------------------------------

Add the following lines to your CMakeLists.txt file:

.. literalinclude:: sources/oneapi/greedy_projection/CMakeLists.txt
   :language: cmake
   :linenos:

After you have made the executable, you can run it. Simply do::

  $ ./greedy_projection

Saving and viewing the result
-----------------------------

You can view the smoothed cloud for example by saving into a VTK file by::

    #include <pcl/io/vtk_io.h>
    ...
    pcl::io::saveVTKFile ("mesh.vtk", triangles);

