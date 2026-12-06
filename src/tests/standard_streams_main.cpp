#include "stream_platform.h"

#include <catch2/catch_session.hpp>

int main(int a_argc, char* a_argv[])
{
  if (!np::prepareProcess())
    return 2;
  return Catch::Session().run(a_argc, a_argv);
}
