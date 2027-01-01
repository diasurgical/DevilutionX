include(functions/devilutionx_library)

add_devilutionx_object_library(libdevilutionx_psp
  power.cpp
)

target_link_libraries(libdevilutionx_psp PUBLIC
  psppower
)
