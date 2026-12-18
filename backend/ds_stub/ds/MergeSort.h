
#pragma once
#include <algorithm>
#include "ds/Vec.h"

template<class T, class Less> void mergeSort(Vec<T>& a, Less less) {
    std::stable_sort(a.data(), a.data() + a.size(), less);
}
