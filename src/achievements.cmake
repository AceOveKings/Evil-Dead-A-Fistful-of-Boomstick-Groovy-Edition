# Use one rcheevos runtime for the existing local rules and the optional
# Recomp Achievements event connection. No account or HTTP client is built.
set(RC_ROOT "${CMAKE_CURRENT_LIST_DIR}/../third_party/rcheevos")
set(RL_ROOT "${CMAKE_CURRENT_LIST_DIR}/../third_party/recomp_achievements")
file(GLOB RC_RULE_SOURCES CONFIGURE_DEPENDS "${RC_ROOT}/src/rcheevos/*.c")
add_library(achievement_runtime STATIC ${RC_RULE_SOURCES}
    ${RC_ROOT}/src/rc_util.c ${RC_ROOT}/src/rc_compat.c ${RC_ROOT}/src/rhash/md5.c
    ${RL_ROOT}/src/rl_achievements.c ${RL_ROOT}/src/rl_ra.c
    ${RL_ROOT}/third_party/cjson/cJSON.c)
target_include_directories(achievement_runtime
    PUBLIC "${RC_ROOT}/include" "${RL_ROOT}/include"
    PRIVATE "${RL_ROOT}/third_party/cjson")
