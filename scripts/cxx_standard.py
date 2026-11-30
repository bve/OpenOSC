"""Use the same C++ dialect for the STM32 images and their host tests."""

Import("env")

env.Append(CXXFLAGS=["-std=gnu++23"])
