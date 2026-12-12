#pragma once

#include <iterator>
#include <utility>

namespace utils
{
    namespace msvc_sort
    {
        constexpr auto INSERTION_SORT_MAX = 32;

        template<typename It, typename Pred> void Med3(const It first, const It mid, const It last, Pred& pred)
        {
            if (pred(*mid, *first))
                std::iter_swap(mid, first);
            if (pred(*last, *mid))
                std::iter_swap(last, mid);
            if (pred(*mid, *first))
                std::iter_swap(mid, first);
        }

        template<typename It, typename Pred> void Median(const It first, const It mid, const It last, Pred& pred)
        {
            if (40 < last - first)
            {
                const auto step = (last - first + 1) / 8;
                Med3(first, first + step, first + 2 * step, pred);
                Med3(mid - step, mid, mid + step, pred);
                Med3(last - 2 * step, last - step, last, pred);
                Med3(first + step, mid, last - step, pred);
            }
            else
                Med3(first, mid, last, pred);
        }

        template<typename It, typename Pred> std::pair<It, It> UnguardedPartition(It first, const It last, Pred& pred)
        {
            const auto mid = first + (last - first) / 2;
            Median(first, mid, last - 1, pred);

            auto pFirst = mid;
            auto pLast = pFirst + 1;

            while (first < pFirst && !pred(*(pFirst - 1), *pFirst) && !pred(*pFirst, *(pFirst - 1)))
                --pFirst;
            while (pLast < last && !pred(*pLast, *pFirst) && !pred(*pFirst, *pLast))
                ++pLast;

            auto gFirst = pLast;
            auto gLast = pFirst;

            for (;;)
            {
                for (; gFirst < last; ++gFirst)
                {
                    if (pred(*pFirst, *gFirst))
                        continue;
                    if (pred(*gFirst, *pFirst))
                        break;
                    std::iter_swap(pLast++, gFirst);
                }

                for (; first < gLast; --gLast)
                {
                    if (pred(*(gLast - 1), *pFirst))
                        continue;
                    if (pred(*pFirst, *(gLast - 1)))
                        break;
                    std::iter_swap(--pFirst, gLast - 1);
                }

                if (gLast == first && gFirst == last)
                    return {pFirst, pLast};

                if (gLast == first)
                {
                    if (pLast != gFirst)
                        std::iter_swap(pFirst, pLast);
                    ++pLast;
                    std::iter_swap(pFirst++, gFirst++);
                }
                else if (gFirst == last)
                {
                    if (--gLast != --pFirst)
                        std::iter_swap(gLast, pFirst);
                    std::iter_swap(pFirst, --pLast);
                }
                else
                    std::iter_swap(gFirst++, --gLast);
            }
        }

        template<typename It, typename Pred> void InsertionSort(const It first, const It last, Pred& pred)
        {
            if (first == last)
                return;

            for (auto next = first; ++next != last;)
            {
                auto value = std::move(*next);
                if (pred(value, *first))
                {
                    std::move_backward(first, next, next + 1);
                    *first = std::move(value);
                    continue;
                }

                auto hole = next;
                for (auto previous = next; pred(value, *--previous); hole = previous)
                    *hole = std::move(*previous);
                *hole = std::move(value);
            }
        }

        template<typename It, typename Diff, typename Value, typename Pred> void PushHeap(const It first, Diff hole, const Diff top, Value&& value, Pred& pred)
        {
            for (auto index = (hole - 1) / 2; top < hole && pred(*(first + index), value); index = (hole - 1) / 2)
            {
                *(first + hole) = std::move(*(first + index));
                hole = index;
            }

            *(first + hole) = std::move(value);
        }

        template<typename It, typename Diff, typename Value, typename Pred>
        void AdjustHeap(const It first, Diff hole, const Diff bottom, Value&& value, Pred& pred)
        {
            const auto top = hole;
            auto index = 2 * hole + 2;
            for (; index < bottom; index = 2 * index + 2)
            {
                if (pred(*(first + index), *(first + (index - 1))))
                    --index;
                *(first + hole) = std::move(*(first + index));
                hole = index;
            }

            if (index == bottom)
            {
                *(first + hole) = std::move(*(first + (bottom - 1)));
                hole = bottom - 1;
            }

            PushHeap(first, hole, top, std::move(value), pred);
        }

        template<typename It, typename Pred> void MakeHeap(const It first, const It last, Pred& pred)
        {
            const auto bottom = last - first;
            for (auto hole = bottom / 2; 0 < hole;)
            {
                --hole;
                auto value = std::move(*(first + hole));
                AdjustHeap(first, hole, bottom, std::move(value), pred);
            }
        }

        template<typename It, typename Pred> void SortHeap(const It first, It last, Pred& pred)
        {
            for (; 1 < last - first; --last)
            {
                auto value = std::move(*(last - 1));
                *(last - 1) = std::move(*first);
                AdjustHeap(first, decltype(last - first){0}, (last - 1) - first, std::move(value), pred);
            }
        }

        template<typename It, typename Diff, typename Pred> void Sort(It first, It last, Diff ideal, Pred& pred)
        {
            Diff count;
            for (; INSERTION_SORT_MAX < (count = last - first) && 0 < ideal;)
            {
                const auto [midFirst, midLast] = UnguardedPartition(first, last, pred);
                ideal /= 2;
                ideal += ideal / 2;

                if (midFirst - first < last - midLast)
                {
                    Sort(first, midFirst, ideal, pred);
                    first = midLast;
                }
                else
                {
                    Sort(midLast, last, ideal, pred);
                    last = midFirst;
                }
            }

            if (INSERTION_SORT_MAX < count)
            {
                MakeHeap(first, last, pred);
                SortHeap(first, last, pred);
            }
            else if (1 < count)
                InsertionSort(first, last, pred);
        }
    } // namespace msvc_sort

    template<std::random_access_iterator It, typename Pred> void MsvcSort(const It first, const It last, Pred pred)
    {
        msvc_sort::Sort(first, last, last - first, pred);
    }
} // namespace utils
