# Additional clean files
cmake_minimum_required(VERSION 3.16)

if("${CONFIG}" STREQUAL "" OR "${CONFIG}" STREQUAL "")
  file(REMOVE_RECURSE
  "CMakeFiles\\adapter_contract_test_autogen.dir\\AutogenUsed.txt"
  "CMakeFiles\\adapter_contract_test_autogen.dir\\ParseCache.txt"
  "CMakeFiles\\desktop_collab_e2e_autogen.dir\\AutogenUsed.txt"
  "CMakeFiles\\desktop_collab_e2e_autogen.dir\\ParseCache.txt"
  "CMakeFiles\\sketchcad_collab_adapter_autogen.dir\\AutogenUsed.txt"
  "CMakeFiles\\sketchcad_collab_adapter_autogen.dir\\ParseCache.txt"
  "adapter_contract_test_autogen"
  "desktop_collab_e2e_autogen"
  "sketchcad_collab_adapter_autogen"
  )
endif()
