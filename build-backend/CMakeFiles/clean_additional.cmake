# Additional clean files
cmake_minimum_required(VERSION 3.16)

if("${CONFIG}" STREQUAL "" OR "${CONFIG}" STREQUAL "")
  file(REMOVE_RECURSE
  "CMakeFiles\\backend_contract_test_autogen.dir\\AutogenUsed.txt"
  "CMakeFiles\\backend_contract_test_autogen.dir\\ParseCache.txt"
  "CMakeFiles\\sketchcad_backend_autogen.dir\\AutogenUsed.txt"
  "CMakeFiles\\sketchcad_backend_autogen.dir\\ParseCache.txt"
  "CMakeFiles\\sketchcad_backend_core_autogen.dir\\AutogenUsed.txt"
  "CMakeFiles\\sketchcad_backend_core_autogen.dir\\ParseCache.txt"
  "backend_contract_test_autogen"
  "sketchcad_backend_autogen"
  "sketchcad_backend_core_autogen"
  "sketchcad_core_build\\CMakeFiles\\sketchcad_core_autogen.dir\\AutogenUsed.txt"
  "sketchcad_core_build\\CMakeFiles\\sketchcad_core_autogen.dir\\ParseCache.txt"
  "sketchcad_core_build\\CMakeFiles\\sketchcad_dwgbridge_autogen.dir\\AutogenUsed.txt"
  "sketchcad_core_build\\CMakeFiles\\sketchcad_dwgbridge_autogen.dir\\ParseCache.txt"
  "sketchcad_core_build\\sketchcad_core_autogen"
  "sketchcad_core_build\\sketchcad_dwgbridge_autogen"
  )
endif()
