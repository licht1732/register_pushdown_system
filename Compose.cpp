#include "Compose.h"

std::vector<Phi> Compose::pre(const Phi& left, const Phi& right) {
    return Phi::composePre(left, right);
}

std::vector<Phi> Compose::middle(const Phi& left, const Phi& right) {
    return Phi::composeMiddle(left, right);
}

std::vector<Phi> Compose::right(const Phi& left, const Phi& right) {
    return Phi::composeRight(left, right);
}
