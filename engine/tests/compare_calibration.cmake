# Fails when the ballistic fingerprint of rules 7 drifts from the committed table.
execute_process(COMMAND ${EXE} 7 OUTPUT_VARIABLE out RESULT_VARIABLE code)
file(READ ${EXPECTED} expected)
if(NOT code EQUAL 0 OR NOT out STREQUAL expected)
    message(FATAL_ERROR "calibration table differs from ${EXPECTED}; a physics change needs a new rules version")
endif()
