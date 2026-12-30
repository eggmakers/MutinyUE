cmake_minimum_required(VERSION 3.20)
project(mutiny_rl CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Shared simulation sources (the same files the UE module compiles).
set(MUTINY_SIM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../Source/MutinyUE/Sim")

add_library(mutiny_rl SHARED
  mutiny_bridge.cpp
  "${MUTINY_SIM_DIR}/MutinySim.cpp"
  "${MUTINY_SIM_DIR}/MutinyCandidates.cpp"
  "${MUTINY_SIM_DIR}/MutinyRlFlow.cpp"
  "${MUTINY_SIM_DIR}/MutinyRlObs.cpp"
)

# mini_ue/CoreMinimal.h is the stand-in for UE's CoreMinimal.h; MutinyUE is the
# include root so "Sim/MutinySim.h" resolves exactly like in the UE module.
target_include_directories(mutiny_rl PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/mini_ue"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../../Source/MutinyUE"
)

if(MSVC)
  target_compile_options(mutiny_rl PRIVATE /utf-8 /W0 /EHsc /fp:precise)
  target_compile_definitions(mutiny_rl PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()


