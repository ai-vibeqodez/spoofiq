# Debian and Ubuntu package of every shared library spoofiq_app can need on Linux. Sourced by
# reusable__common__linux_baseline.yml (which installs exactly these into the containers the
# binaries are tried in) and by on_wfd__release.yml (README-INSTALL.txt names them). A library
# the executables link at start that is not in the table fails both, instead of shipping.

package_of() {
    case "$1" in
        libOpenGL.so.0) echo libopengl0 ;;      # OpenGL::GL is libOpenGL on GLVND; linked at start
        libGLX.so.0) echo libglx0 ;;
        libGL.so.1) echo libgl1 ;;
        libX11.so.6) echo libx11-6 ;;
        libXrandr.so.2) echo libxrandr2 ;;
        libXinerama.so.1) echo libxinerama1 ;;
        libXcursor.so.1) echo libxcursor1 ;;
        libXi.so.6) echo libxi6 ;;
        *) return 1 ;;
    esac
}

# Linked at start, so needed in every mode, --cli included.
LINKED_AT_START='libopengl0 libglx0 libgl1'
# Needed by the graphical interface only: GLFW loads libGL and the X11 libraries when it starts,
# and does without libXrandr and libXinerama when they are absent.
GUI_ONLY='libgl1 libglu1-mesa libx11-6 libxrandr2 libxinerama1 libxcursor1 libxi6'

# Every runtime package, without repeats, in package-name order.
# shellcheck disable=SC2034  # RUNTIME_PACKAGES is read by the script that sources this file
# shellcheck disable=SC2086  # the two lists are split into words on purpose
RUNTIME_PACKAGES="$(printf '%s\n' $LINKED_AT_START $GUI_ONLY | sort -u | tr '\n' ' ')"

# The shared libraries an executable loads at start, sorted: its DT_NEEDED entries without the C
# runtime (glibc and its loader), which every system the archives run on has. The glibc the
# executable needs is read from its symbol versions, not from this list; a libstdc++ or libgcc_s
# in it means the C++ runtime was not linked in, which the callers treat as an error.
linked_libraries() {
    # sed, not grep -v: a binary that links nothing but the C runtime is the normal case, and grep
    # exits with 1 on an empty selection, which `set -e` of the callers would take as a failure.
    readelf -d "$1" | sed -n 's/^.*(NEEDED).*\[\(.*\)\]$/\1/p' |
        sed -e '/^libc\.so\.6$/d' -e '/^libm\.so\.6$/d' -e '/^ld-linux-x86-64\.so\.2$/d' | sort
}
