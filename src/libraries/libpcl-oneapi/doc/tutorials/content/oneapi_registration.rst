.. _oneapi_registration:

The PCL Registration API
------------------------
For details regarding the PCL Registration module and it's internal algorithmic
details, please refer to the registration documentation under:
doc/tutorials/content/registration_api.rst

In this implementation, only the standard Iterative Closest Point has been
optimized using Intel :sup:`®` OneAPI. Joint ICP and Generalized ICP
are not currently optmized with OneAPI.

Iterative Closest Point
-----------------------

Iterative closest point (ICP) is an algorithm employed to minimize the
difference between two clouds of points.

The ICP steps are:

1. For each point in the source point cloud, match the closest point in the
   reference/target point cloud.
2. Estimate the combination of rotation and translation using a
   root mean square point to point distance metric minimization technique which
   will best align each source point to its match found in the previous step.
3. Transform the source points using the obtained transformation.
4. Iterate (re-associate the points, and so on).

The code
--------

First, create a file, let's say, ``oneapi_icp_example.cpp`` in your favorite editor, and
place the following code inside it:

.. literalinclude:: sources/oneapi/registration/oneapi_icp_example.cpp
   :language: cpp
   :linenos:

The explanation
---------------

Now, let's break down the code piece by piece.

In lines:

.. literalinclude:: sources/oneapi/registration/oneapi_icp_example.cpp
   :language: cpp
   :lines: 19-27

we define two input Point Clouds (src, tgt) and declare the output point cloud.
Then, fill in the data for the input point clouds.

Then, lines:

.. literalinclude:: sources/oneapi/registration/oneapi_icp_example.cpp
   :language: cpp
   :lines: 30-34

declare the OneAPI optimized version of ICP and set the input configuration
parameters.

In line:

.. literalinclude:: sources/oneapi/registration/oneapi_icp_example.cpp
   :language: cpp
   :lines: 36-40

we set the two input point clouds for the ICP module and finally call the
method to align the two point clouds. The align method populates the output
point cloud, passed as a parameter, with src point cloud transformed using the
computed transformation matrix.

Finally:

.. literalinclude:: sources/oneapi/registration/oneapi_icp_example.cpp
   :language: cpp
   :lines: 42-44

get the computed matrix transformation, print it and save transformed
point cloud.

Compiling and running the program
---------------------------------

Add the following lines to your CMakeLists.txt file:

.. literalinclude:: sources/oneapi/registration/CMakeLists.txt
   :language: cmake
   :linenos:

Source the oneAPI environment::

  $ source /opt/intel/oneapi/setvars.sh

Build the code::

  $ mkdir build && cd build
  $ cmake ../ 
  $ make -j

After you have made the executable, you can run it. Simply do::

  $ ./oneapi_icp_example

You will see an output similar to::

  Transform Matrix:
  0.998886  0.0107214  0.0457269  0.0791018
  -0.0095072    0.99959 -0.0266714  0.0252342
  -0.0459948  0.0262073   0.998591  0.0676732
         0          0          0          1
