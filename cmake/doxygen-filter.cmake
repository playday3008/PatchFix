# Doxygen INPUT_FILTER: prints the file named by the last argument with #elifdef and #elifndef
# spelled as #elif, which Doxygen's preprocessor reads as plain #elif and so takes the wrong
# branch. OUT is a directory for the rewritten copy.
math(EXPR last "${CMAKE_ARGC} - 1")
set(input "${CMAKE_ARGV${last}}")

file(READ "${input}" text)
string(REGEX REPLACE "(^|\n)([ \t]*#[ \t]*)elifdef[ \t]+([A-Za-z0-9_]+)" "\\1\\2elif defined(\\3)" text "${text}")
string(REGEX REPLACE "(^|\n)([ \t]*#[ \t]*)elifndef[ \t]+([A-Za-z0-9_]+)" "\\1\\2elif !defined(\\3)" text "${text}")

string(SHA1 name "${input}")
file(WRITE "${OUT}/${name}" "${text}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${OUT}/${name}")
