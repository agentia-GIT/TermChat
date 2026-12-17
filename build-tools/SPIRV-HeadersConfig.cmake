# En-têtes SPIR-V copiés dans le dossier de compilation (évite d'ajouter /usr/include à MinGW).
if(NOT TARGET SPIRV-Headers::SPIRV-Headers)
  add_library(SPIRV-Headers::SPIRV-Headers INTERFACE IMPORTED)
  set_target_properties(SPIRV-Headers::SPIRV-Headers PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${TERMCHAT_DEPS}/inc")
endif()
set(SPIRV-Headers_FOUND TRUE)
