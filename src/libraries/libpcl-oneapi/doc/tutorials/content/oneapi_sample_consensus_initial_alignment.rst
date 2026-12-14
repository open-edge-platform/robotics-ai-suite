.. _oneapi_voxel_grid:

Using SampleConsensusInitialAligment to initial align two point clouds
----------------------------------------------------

In this tutorial we will learn how to initial align two point clouds, using SCIA, given the transformation 4x4 matrix.


The code:
--------------

Create a file, let's say, ``oneapi_scia.cpp`` and place the following inside it:

.. literalinclude:: sources/oneapi/sample_consensus_initial_alignment/oneapi_scia.cpp
   :language: cpp
   :linenos:


The explanation
---------------

Now, let's explain the code in detail.

Load source/target/fpfh_source/fpfh_target PCD file

.. literalinclude:: sources/oneapi/sample_consensus_initial_alignment/oneapi_scia.cpp
   :language: cpp
   :lines: 18-27

Then, load the example source/target/fpfh_source/fpfh_target PCD into a PointCloud<PointXYZ/FPFHSignature33>.

.. literalinclude:: sources/oneapi/sample_consensus_initial_alignment/oneapi_scia.cpp
   :language: cpp
   :lines: 28-37

Next start to compute the model.

.. literalinclude:: sources/oneapi/sample_consensus_initial_alignment/oneapi_scia.cpp
   :language: cpp
   :lines: 39-56

Result(output log).

.. literalinclude:: sources/oneapi/sample_consensus_initial_alignment/oneapi_scia.cpp
   :language: cpp
   :lines: 58-59

Compiling and running the program
---------------------------------

Add the following lines to your CMakeLists.txt file:

.. literalinclude:: sources/oneapi/sample_consensus_initial_alignment/CMakeLists.txt
   :language: cmake
   :linenos:

Source the oneAPI environment::

  $ source /opt/intel/oneapi/setvars.sh

Build the code::

  $ mkdir build && cd build
  $ cmake ../
  $ make -j

After you have made the executable, you can run it. Simply do::

  $ ./oneapi_scia

You will see something similar to::

   [oneapi SCIA] Transformation Matrix 4x4 = 
    0.268113 -0.734448 -0.623458  0.289958
    0.748389 -0.248733  0.614853 -0.208532
   -0.606653  -0.63144  0.482965  0.229585
           0         0         0         1
