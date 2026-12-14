.. _oneapi_statistical_outlier_removal:

Removing outliers using a StatisticalOutlierRemoval filter
----------------------------------------------------------

In this tutorial we will learn how to remove noisy measurements, e.g. outliers,
from a point cloud dataset using statistical analysis techniques.  This is oneapi optimization
version of pcl::StatisticalOutlierRemoval.

For more info of StatusticalOutlierRemoval filter, refer to `this page.
<https://pointclouds.org/documentation/tutorials/statistical_outlier.html>`_

The code
--------

Create a file, let's say, ``oneapi_statistical_outlier_removal.cpp`` in your favorite
editor, and place the following inside it:

.. literalinclude:: sources/oneapi/statistical_outlier_removal/oneapi_statistical_outlier_removal.cpp
   :language: cpp
   :linenos:

The explanation
---------------

Now, let's break down the code piece by piece.

The following lines of code will read the point cloud data from disk.

.. literalinclude:: sources/oneapi/statistical_outlier_removal/oneapi_statistical_outlier_removal.cpp
   :language: cpp
   :lines: 12-15

Then, a *pcl::StatisticalOutlierRemoval* filter is created. The number of
neighbors to analyze for each point is set to 50, and the standard deviation
multiplier to 1. What this means is that all points who have a distance larger
than 1 standard deviation of the mean distance to the query point will be
marked as outliers and removed. The output is computed and stored in
*cloud_filtered*.

.. literalinclude:: sources/oneapi/statistical_outlier_removal/oneapi_statistical_outlier_removal.cpp
   :language: cpp
   :lines: 22-27

The remaining data (inliers) is written to disk for later inspection.

.. literalinclude:: sources/oneapi/statistical_outlier_removal/oneapi_statistical_outlier_removal.cpp
   :language: cpp
   :lines: 32-32


Then, the filter is called with the same parameters, but with the output
negated, to obtain the outliers (e.g., the points that were filtered).

.. literalinclude:: sources/oneapi/statistical_outlier_removal/oneapi_statistical_outlier_removal.cpp
   :language: cpp
   :lines: 35-36


And the data is written back to disk.

.. literalinclude:: sources/oneapi/statistical_outlier_removal/oneapi_statistical_outlier_removal.cpp
   :language: cpp
   :lines: 37


Compiling and running the program
---------------------------------

Add the following lines to your CMakeLists.txt file:

.. literalinclude:: sources/oneapi/statistical_outlier_removal/CMakeLists.txt
   :language: cmake
   :linenos:

After you have made the executable, you can run it. Simply do::

  $ ./oneapi_statistical_outlier_removal

You will see something similar to::

  Cloud before filtering:
  header: seq: 0 stamp: 0 frame_id:

  points[]: 460400
  width: 460400
  height: 1
  is_dense: 1
  sensor origin (xyz): [0, 0, 0] / orientation (xyzw): [0, 0, 0, 1]

  Cloud after filtering:
  header: seq: 0 stamp: 0 frame_id:

  points[]: 451410
  width: 451410
  height: 1
  is_dense: 1
  sensor origin (xyz): [0, 0, 0] / orientation (xyzw): [0, 0, 0, 1]

