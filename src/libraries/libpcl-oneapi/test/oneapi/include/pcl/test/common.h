#include <fstream>
#include <chrono>

std::string getAbsolutePath(std::string image_name)
{
  std::vector<std::string> possible_test_file_path = {"../data/" + image_name,
                                                  "../../" + image_name,
                                                  "../test/" + image_name,
                                                  "../test/oneapi/data/" + image_name,
                                                  "/opt/intel/pcl/oneapi/data/" + image_name};
  std::string absolute_path (image_name);

  for (auto &file : possible_test_file_path)
  {
    std::ifstream f(file);
    if (f.is_open())
    {
      absolute_path = file;
      break;
    }
  }
  return absolute_path;
}

inline double getTimeStamp()
{
  namespace sc = std::chrono;
  sc::system_clock::duration d = sc::system_clock::now().time_since_epoch();
  sc::seconds s = sc::duration_cast<sc::seconds>(d);
  return s.count() + (sc::duration_cast<sc::microseconds>(d - s).count()) / 1e6;
}
