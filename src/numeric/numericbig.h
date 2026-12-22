// Exact signed integers for calculations whose intermediate range exceeds 128 bits.
// Base 2^32 limbs; no floating point, platform-dependent signed overflow, or external runtime.
#pragma once
#include <stdint.h>
#include <vector>
#include <algorithm>
#include <stdexcept>
#include <intrin.h>
#include "fastpath.h"
namespace numeric {
inline FastPath integerDivision;
// Values that fit int64 use native arithmetic (see Integer). Always on in the game; the tests
// switch it off to compare with the limb arithmetic, and may set a verifier.
inline FastPath smallIntegers;

// An Integer's limbs. The game's terms and their products fit 256 bits, so those stay inline:
// the hooks on per-ship and per-design paths do their arithmetic without heap allocation. Only
// the rare wider value (the exponential fallback's precision) goes to the heap.
class Words {
    static constexpr size_t kInline = 8;
    uint32_t local[kInline];
    uint32_t* heap = nullptr;
    size_t count = 0, capacity = kInline;
    uint32_t* data() { return heap ? heap : local; }
    const uint32_t* data() const { return heap ? heap : local; }
    void reserve(size_t n) {
        if (n <= capacity)
            return;
        size_t grown = (std::max)(n, capacity * 2);
        auto* p = new uint32_t[grown];
        std::copy(data(), data() + count, p);
        if (heap)
            delete[] heap;
        heap = p;
        capacity = grown;
    }
    void release() {
        if (heap)
            delete[] heap;
        heap = nullptr;
        count = 0;
        capacity = kInline;
    }
    void copyFrom(const Words& other) {
        if (!other.count) {
            count = 0;
            return;
        }
        reserve(other.count);
        std::copy(other.data(), other.data() + other.count, data());
        count = other.count;
    }
    void takeFrom(Words& other) {
        if (other.heap) {
            heap = other.heap;
            capacity = other.capacity;
            count = other.count;
            other.heap = nullptr;
            other.capacity = kInline;
        } else {
            std::copy(other.local, other.local + other.count, local);
            count = other.count;
        }
        other.count = 0;
    }

  public:
    Words() = default;
    Words(const Words& other) { copyFrom(other); }
    Words(Words&& other) noexcept { takeFrom(other); }
    Words& operator=(const Words& other) {
        if (this != &other) {
            count = 0;
            copyFrom(other);
        }
        return *this;
    }
    Words& operator=(Words&& other) noexcept {
        if (this != &other) {
            release();
            takeFrom(other);
        }
        return *this;
    }
    ~Words() {
        if (heap)
            delete[] heap;
    }
    size_t size() const { return count; }
    bool empty() const { return count == 0; }
    uint32_t& operator[](size_t i) { return data()[i]; }
    uint32_t operator[](size_t i) const { return data()[i]; }
    uint32_t back() const { return data()[count - 1]; }
    void pop_back() { --count; }
    void push_back(uint32_t value) {
        reserve(count + 1);
        data()[count++] = value;
    }
    void resize(size_t n, uint32_t value) {
        reserve(n);
        for (size_t i = count; i < n; ++i)
            data()[i] = value;
        count = n;
    }
    uint32_t* begin() { return data(); }
    uint32_t* end() { return data() + count; }
    bool operator==(const Words& other) const {
        return count == other.count && std::equal(data(), data() + count, other.data());
    }
};
// A value that fits int64 stays a native int64 (`narrow`) while smallIntegers is active: adds,
// subtracts, multiplies and divides use checked native instructions and fall back to the limbs
// only when the exact result does not fit. Results are canonical: while the path is active, a
// value that fits int64 is always small, so equal values compare equal by representation.
// Every operation also accepts either representation from either operand, so switching the path
// off (a verifier mismatch) leaves existing values usable.
class Integer {
    Words words;
    bool negative = false;
    bool narrow = false;
    int64_t value = 0;
    void Normalize() {
        while (!words.empty() && !words.back())
            words.pop_back();
        if (words.empty())
            negative = false;
    }
    // Wide representation of a narrow value; no-op for a wide one.
    void Widen() {
        if (!narrow)
            return;
        const int64_t v = value;
        narrow = false;
        value = 0;
        words = Words();
        negative = v < 0;
        uint64_t m = negative ? uint64_t(0) - static_cast<uint64_t>(v) : static_cast<uint64_t>(v);
        if (m) {
            words.push_back(static_cast<uint32_t>(m));
            if (m >> 32)
                words.push_back(static_cast<uint32_t>(m >> 32));
        }
    }
    static Integer Widened(const Integer& x) {
        Integer w = x;
        w.Widen();
        return w;
    }
    // The canonical narrow form of a wide result, while the path is active.
    void Shrink() {
        if (narrow || words.size() > 2 || !smallIntegers.Active())
            return;
        uint64_t m = words.empty() ? 0 : words[0];
        if (words.size() == 2)
            m |= uint64_t(words[1]) << 32;
        if (negative ? m > (uint64_t(1) << 63) : m > static_cast<uint64_t>(INT64_MAX))
            return;
        value = negative ? static_cast<int64_t>(uint64_t(0) - m) : static_cast<int64_t>(m);
        narrow = true;
        negative = false;
        words = Words();
    }
    static bool Fast(const Integer& a, const Integer& b) {
        return a.narrow && b.narrow && smallIntegers.Active();
    }
    static Integer Small(int64_t v) {
        Integer r;
        r.narrow = true;
        r.value = v;
        return r;
    }
    // With a verifier, the wide calculation is the result; the fast one is only compared.
    static Integer Checked(Integer fast, Integer reference) {
        reference.Shrink();
        smallIntegers.Compared(fast == reference);
        return reference;
    }

    // The limb algorithms. Both operands must be wide.
    static int AbsCompare(const Integer& a, const Integer& b) {
        if (a.words.size() != b.words.size())
            return a.words.size() < b.words.size() ? -1 : 1;
        for (size_t i = a.words.size(); i > 0; --i)
            if (a.words[i - 1] != b.words[i - 1])
                return a.words[i - 1] < b.words[i - 1] ? -1 : 1;
        return 0;
    }
    void AddMagnitude(const Integer& b) {
        size_t size = (std::max)(words.size(), b.words.size());
        words.resize(size, 0);
        uint64_t carry = 0;
        for (size_t i = 0; i < size; ++i) {
            uint64_t sum = uint64_t(words[i]) + (i < b.words.size() ? b.words[i] : 0) + carry;
            words[i] = static_cast<uint32_t>(sum);
            carry = sum >> 32;
        }
        if (carry)
            words.push_back(static_cast<uint32_t>(carry));
    }
    // Requires |*this| >= |b|.
    void SubMagnitude(const Integer& b) {
        uint64_t borrow = 0;
        for (size_t i = 0; i < words.size(); ++i) {
            uint64_t sub = (i < b.words.size() ? uint64_t(b.words[i]) : 0) + borrow;
            uint64_t prior = words[i];
            words[i] = static_cast<uint32_t>(prior - sub);
            borrow = prior < sub;
        }
        Normalize();
    }
    void ShiftBit(bool bit) {
        uint32_t carry = bit ? 1 : 0;
        for (auto& w : words) {
            uint32_t next = w >> 31;
            w = (w << 1) | carry;
            carry = next;
        }
        if (carry)
            words.push_back(carry);
    }
    void WideAdd(const Integer& b) {
        if (negative == b.negative)
            AddMagnitude(b);
        else {
            int cmp = AbsCompare(*this, b);
            if (cmp >= 0)
                SubMagnitude(b);
            else {
                Integer result = b;
                result.SubMagnitude(*this);
                *this = std::move(result);
            }
        }
        Normalize();
    }
    static Integer WideSum(const Integer& a, const Integer& b) {
        Integer r = Widened(a);
        if (b.narrow)
            r.WideAdd(Widened(b));
        else
            r.WideAdd(b);
        r.Shrink();
        return r;
    }
    static Integer WideProduct(const Integer& x, const Integer& y) {
        const Integer a = Widened(x), b = Widened(y);
        Integer result;
        if (a.words.empty() || b.words.empty())
            return result.Canonical();
        result.narrow = false;
        result.negative = a.negative != b.negative;
        result.words.resize(a.words.size() + b.words.size(), 0);
        for (size_t i = 0; i < a.words.size(); ++i) {
            uint64_t carry = 0;
            for (size_t j = 0; j < b.words.size(); ++j) {
                uint64_t product = uint64_t(a.words[i]) * b.words[j] + result.words[i + j] + carry;
                result.words[i + j] = static_cast<uint32_t>(product);
                carry = product >> 32;
            }
            result.words[i + b.words.size()] = static_cast<uint32_t>(carry);
        }
        result.Normalize();
        result.Shrink();
        return result;
    }
    // Zero in the representation the path calls for.
    Integer Canonical() {
        Shrink();
        return std::move(*this);
    }
    static int WideCompare(const Integer& x, const Integer& y) {
        const Integer a = Widened(x), b = Widened(y);
        if (a.negative != b.negative)
            return a.negative ? -1 : 1;
        int c = AbsCompare(a, b);
        return a.negative ? -c : c;
    }

  public:
    Integer() {
        if (smallIntegers.Active())
            narrow = true;
    }
    explicit Integer(int64_t v) {
        if (smallIntegers.Active()) {
            narrow = true;
            value = v;
            return;
        }
        negative = v < 0;
        uint64_t m = negative ? uint64_t(0) - static_cast<uint64_t>(v) : static_cast<uint64_t>(v);
        if (m) {
            words.push_back(static_cast<uint32_t>(m));
            if (m >> 32)
                words.push_back(static_cast<uint32_t>(m >> 32));
        }
    }
    bool Zero() const { return narrow ? value == 0 : words.empty(); }
    bool Negative() const { return narrow ? value < 0 : negative; }
    bool Positive() const { return narrow ? value > 0 : !negative && !words.empty(); }
    size_t Bits() const {
        if (narrow) {
            uint64_t m = value < 0 ? uint64_t(0) - static_cast<uint64_t>(value) : static_cast<uint64_t>(value);
            size_t bits = 0;
            while (m) {
                ++bits;
                m >>= 1;
            }
            return bits;
        }
        if (words.empty())
            return 0;
        size_t bits = (words.size() - 1) * 32;
        uint32_t top = words.back();
        while (top) {
            ++bits;
            top >>= 1;
        }
        return bits;
    }
    Integer Abs() const {
        if (narrow && value != INT64_MIN && smallIntegers.Active())
            return Small(value < 0 ? -value : value);
        Integer v = Widened(*this);
        v.negative = false;
        v.Shrink();
        return v;
    }
    Integer operator-() const {
        if (narrow && value != INT64_MIN && smallIntegers.Active())
            return Small(-value);
        Integer v = Widened(*this);
        if (!v.words.empty())
            v.negative = !v.negative;
        v.Shrink();
        return v;
    }
    int Compare(const Integer& b) const {
        if (narrow && b.narrow)
            return value < b.value ? -1 : value > b.value ? 1 : 0;
        return WideCompare(*this, b);
    }
    bool operator==(const Integer& b) const {
        if (narrow && b.narrow)
            return value == b.value;
        if (!narrow && !b.narrow)
            return negative == b.negative && words == b.words;
        return WideCompare(*this, b) == 0;
    }
    bool operator<(const Integer& b) const { return Compare(b) < 0; }
    Integer& operator+=(const Integer& b) {
        if (Fast(*this, b)) {
            const int64_t a = value;
            const int64_t r = static_cast<int64_t>(static_cast<uint64_t>(a) + static_cast<uint64_t>(b.value));
            if (((a ^ r) & (b.value ^ r)) >= 0) {
                if (smallIntegers.verify)
                    return *this = Checked(Small(r), WideSum(*this, b));
                value = r;
                return *this;
            }
        }
        return *this = WideSum(*this, b);
    }
    Integer& operator-=(const Integer& b) { return *this += -b; }
    friend Integer operator+(Integer a, const Integer& b) { return a += b; }
    friend Integer operator-(Integer a, const Integer& b) { return a -= b; }
    friend Integer operator*(const Integer& a, const Integer& b) {
        if (Fast(a, b)) {
            int64_t high;
            const int64_t low = _mul128(a.value, b.value, &high);
            if (high == (low >> 63)) {
                if (smallIntegers.verify)
                    return Checked(Small(low), WideProduct(a, b));
                return Small(low);
            }
        }
        return WideProduct(a, b);
    }

  private:
    static void DivideBits(const Integer& numerator, const Integer& denominator, Integer& q, Integer& r) {
        auto divisor = denominator;
        divisor.negative = false;
        q.words.resize(numerator.words.size(), 0);
        for (size_t limb = numerator.words.size(); limb > 0; --limb)
            for (int bit = 31; bit >= 0; --bit) {
                r.ShiftBit(((numerator.words[limb - 1] >> bit) & 1) != 0);
                if (AbsCompare(r, divisor) >= 0) {
                    r.SubMagnitude(divisor);
                    q.words[limb - 1] |= uint32_t(1) << bit;
                }
            }
        q.negative = numerator.negative != denominator.negative;
        r.negative = numerator.negative;
        q.Normalize();
        r.Normalize();
    }

    static void DivideWord(const Integer& numerator, const Integer& denominator, Integer& q, Integer& r) {
        const uint32_t d = denominator.words[0];
        uint64_t rem = 0;
        q.words.resize(numerator.words.size(), 0);
        for (size_t i = numerator.words.size(); i > 0; --i) {
            // rem < d, so the dividend fits in 64 bits and the quotient in one word.
            const uint64_t chunk = (rem << 32) | numerator.words[i - 1];
            q.words[i - 1] = static_cast<uint32_t>(chunk / d);
            rem = chunk % d;
        }
        q.negative = numerator.negative != denominator.negative;
        q.Normalize();
        if (rem) {
            r.words.push_back(static_cast<uint32_t>(rem));
            r.negative = numerator.negative;
        }
    }

    // Truncating division on wide operands; q and r come back canonical.
    static void WideDivMod(const Integer& n, const Integer& d, Integer& quotient, Integer& remainder) {
        const Integer numerator = Widened(n), denominator = Widened(d);
        Integer q, r;
        q.narrow = r.narrow = false;
        if (denominator.words.size() == 1 && integerDivision.Active()) {
            DivideWord(numerator, denominator, q, r);
            if (integerDivision.verify) {
                Integer refQ, refR;
                refQ.narrow = refR.narrow = false;
                DivideBits(numerator, denominator, refQ, refR);
                integerDivision.Compared(q == refQ && r == refR);
                q = std::move(refQ);
                r = std::move(refR);
            }
        } else {
            DivideBits(numerator, denominator, q, r);
        }
        q.Shrink();
        r.Shrink();
        quotient = std::move(q);
        remainder = std::move(r);
    }

  public:
    static void DivMod(const Integer& numerator, const Integer& denominator, Integer& quotient, Integer& remainder) {
        if (denominator.Zero())
            throw std::domain_error("integer division by zero");
        // Local outputs permit aliases with either input, including during verification.
        if (Fast(numerator, denominator) && !(numerator.value == INT64_MIN && denominator.value == -1)) {
            Integer q = Small(numerator.value / denominator.value), r = Small(numerator.value % denominator.value);
            if (smallIntegers.verify) {
                Integer refQ, refR;
                WideDivMod(numerator, denominator, refQ, refR);
                refQ.Shrink();
                refR.Shrink();
                smallIntegers.Compared(q == refQ && r == refR);
                q = std::move(refQ);
                r = std::move(refR);
            }
            quotient = std::move(q);
            remainder = std::move(r);
            return;
        }
        WideDivMod(numerator, denominator, quotient, remainder);
    }
    friend Integer operator/(const Integer& a, const Integer& b) {
        if (Fast(a, b) && !smallIntegers.verify && b.value != 0 && !(a.value == INT64_MIN && b.value == -1))
            return Small(a.value / b.value);
        Integer q, r;
        DivMod(a, b, q, r);
        return q;
    }
    friend Integer operator%(const Integer& a, const Integer& b) {
        if (Fast(a, b) && !smallIntegers.verify && b.value != 0 && !(a.value == INT64_MIN && b.value == -1))
            return Small(a.value % b.value);
        Integer q, r;
        DivMod(a, b, q, r);
        return r;
    }
    // Arithmetic right shifts and cleared low bits round down, unlike signed IDIV.
    Integer FloorDivide(const Integer& positiveDivisor) const {
        Integer q, r;
        DivMod(*this, positiveDivisor, q, r);
        if (Negative() && !r.Zero())
            q -= Integer(1);
        return q;
    }
    int64_t Clamp() const {
        if (narrow)
            return value;
        if (words.empty())
            return 0;
        if (words.size() > 2)
            return negative ? INT64_MIN : INT64_MAX;
        uint64_t v = words[0];
        if (words.size() == 2)
            v |= uint64_t(words[1]) << 32;
        uint64_t limit = negative ? uint64_t(1) << 63 : static_cast<uint64_t>(INT64_MAX);
        if (v >= limit)
            return negative ? INT64_MIN : INT64_MAX;
        return negative ? -static_cast<int64_t>(v) : static_cast<int64_t>(v);
    }
};
} // namespace numeric
