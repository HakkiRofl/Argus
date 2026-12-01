# argus — исполняемое приложение.

add_executable(argus main.cpp)
argus_set_target_warnings(argus)

target_link_libraries(argus PRIVATE argus_core)

# Запускать из корня репозитория (клика «debug» из студии), чтобы
# config/default.toml находился по относительному пути.
set_target_properties(argus PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${ARGUS_ROOT}")