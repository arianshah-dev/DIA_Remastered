#!/usr/bin/env sh
DIA=$1
SHAPE_DTD=$2
DIAGRAM=$3

FAILED=0

set -x

# Export into a temporary directory: the shape export also writes an icon
# (rt.png) next to the shape, which used to be left in the source tree
TMPDIR=$(mktemp -d) || exit 1
trap 'rm -rf "${TMPDIR}"' EXIT

${DIA} ${DIAGRAM} --export="${TMPDIR}/rt.shape" || exit 1
xmllint --noout --dtdvalid ${SHAPE_DTD} "${TMPDIR}/rt.shape" || exit 2

exit 0
