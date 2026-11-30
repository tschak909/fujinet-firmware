/* c1p_inline.h -- core1 serves a bus cycle without a call (checksram --no-calls), and
 * compilers differ on what they inline, so everything on its path is forced inline. */
#ifndef C1P_INLINE_H
#define C1P_INLINE_H

#if defined(__GNUC__)
#define C1P_INLINE static inline __attribute__((always_inline))
#else
#define C1P_INLINE static inline
#endif

#endif /* C1P_INLINE_H */
