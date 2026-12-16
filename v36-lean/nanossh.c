/*
 * nanossh.c - Nano SSH Server, portable core (v36-lean).
 *
 * The server of v33-portable - ecdh-sha2-nistp256,
 * ecdsa-sha2-nistp256, chacha20-poly1305@openssh.com, password
 * authentication, one session channel that says "Hello World" - in ISO C99
 * with no compiler extensions or assembly. SHA constant generation
 * requires double precision and sqrt().  See nanossh.h for the platform
 * interface and optimization_log.txt for design, sizes and tests.
 *
 * Everything the protocol needs is built on one arithmetic routine,
 * fp_add(): 256-bit modular addition and subtraction a byte at a time.
 * Multiplication is 512 of those, P-256 is a few dozen multiplications
 * per scalar bit, Poly1305 runs on the same routine with a third modulus,
 * and the SHA-256 constants are generated separately at startup. This makes
 * the code small and slow: a login is about 21,000 multiplications, some
 * 700 million additions of two bytes.
 */
#include "nanossh.h"
#include <string.h>

#define MAXPKT NANOSSH_MAXPKT

/* ---- big-endian and little-endian 32-bit words, a byte at a time ---- */

static uint32_t get32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
	       (uint32_t)p[2] << 8 | p[3];
}

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static uint32_t get32le(const uint8_t *p)
{
	return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 |
	       (uint32_t)p[1] << 8 | p[0];
}

/* Copy one field and return the position of the next. */
static uint8_t *append(uint8_t *dst, const void *src, size_t n)
{
	memcpy(dst, src, n);
	return dst + n;
}

/* ---- arithmetic modulo p, n and 2^130 - 5 ----
 * Numbers are 32 bytes, most significant first, and live in 16 mutable
 * slots followed by four constants, addressed by number. */

#define FE 32
enum { D, X2, Y2, K, ZERO, KN, T0, X1, Y1, Z1, SX, SY, SZ, T1, T2, T3 };
/* D     the host key's secret scalar
 * X2 Y2 the point P a multiplication starts from, then its result;
 *       ECDSA's r and s; Poly1305's accumulator and key
 * K     the scalar: ephemeral secret, ECDSA nonce; Poly1305 key
 * ZERO  never written
 * KN    K + n, the scalar the ladder really uses
 * X1 Y1 Z1  the ladder's R (projective); X1 is ECDSA's message hash
 * SX SY SZ  the ladder's S = R + P
 * T0..T3    scratch; T0 is the inverse fp_inv() computes */

#define W(s) (slot + FE * (s))

/* Repeated substrings in the three moduli and SSH messages. Bytes
 * 0xcb..0xe5 are absent from these literals. A byte in this range
 * copies 3..29 bytes from the distance in the next byte. Copying
 * forwards from distance one repeats a single byte. */
#define COPY(length, distance) (0xc8 + (length)), (distance)
#define Z(n) 0, COPY((n) - 1, 1)
#define FF(n) 255, COPY((n) - 1, 1)
#define KEXINIT_LEN 165
#define KS_LEN 108
#define AUTH_LEN 55
#define SESSION_LEN 47
#define HELLO_LEN (4 + KEXINIT_LEN + KS_LEN)
#define POINT_LEN (4 + 65)
#define SIG_HEAD 31
#define REPLY_LEN (KS_LEN + POINT_LEN + SIG_HEAD)
#define VERSION_LEN 21
enum { ONE = 16, PRIME, ORDER, POLY };
#define messages W(PRIME)
static uint8_t slot[(POLY + 1) * FE + AUTH_LEN + 13 + SESSION_LEN + HELLO_LEN +
			POINT_LEN + SIG_HEAD];
#define modulus messages
#define auth (modulus + 3 * FE)
/* The last '3' in password123 is also SSH_MSG_USERAUTH_FAILURE (51).
 * The packed copy supplies the method list and partial-success flag. */
#define failure (auth + AUTH_LEN - 1)
#define session (failure + 14)
#define hello (session + SESSION_LEN)
#define KS (hello + 4 + KEXINIT_LEN)
static uint8_t version[VERSION_LEN] = {
	/* Server identification including the string length and CR LF. */
	0, 0, 0, 15, 'S', 'S', 'H', '-', '2', '.', '0', '-',
	'N', 'a', 'n', 'o', 'S', 'S', 'H', '\r', '\n',
};
static const uint8_t packed[] = {
	/* Last byte of ONE (leading zeros in BSS), p, n and 2^130-5. */
	1,
	FF(4), 0, 0, 0, 1, Z(12), FF(16),
	COPY(12, 20), 0xbc, 0xe6, 0xfa, 0xad, 0xa7, 0x17, 0x9e, 0x84,
	0xf3, 0xb9, 0xca, 0xc2, 0xfc, 0x63, 0x25, 0x51,
	Z(15), 3, COPY(15, 60), 0xfb,
	/* The only acceptable USERAUTH_REQUEST */
	50, COPY(3, 33), 4, 'u', 's', 'e', 'r',
	COPY(3, 8), 14, 's', 's', 'h', '-', 'c', 'o', 'n', 'n', 'e', 'c', 't',
	'i', 'o', 'n', COPY(3, 18), 8, 'p', 'a', 's', 's', 'w', 'o', 'r', 'd',
	COPY(4, 71), 11, COPY(8, 13), '1', '2', '3',
	COPY(13, 28),
	/* Length-prefixed OPEN_CONFIRMATION, DATA and CLOSE payloads.
	 * The four bytes after each type are the recipient channel. */
	17, 91, COPY(10, 102), 0x80, COPY(3, 11), 0x40, 0,
	22, 94, COPY(7, 18), 13, 'H', 'e', 'l', 'l', 'o', ' ', 'W', 'o', 'r', 'l', 'd',
	'\r', '\n', 5, 97, COPY(7, 23),
	/* I_S starts with the last three zeros of COPY(7, 23). */
	KEXINIT_LEN, 20, Z(19), 18,
	'e','c','d','h','-','s','h','a','2','-','n','i','s','t','p','2','5','6',
	COPY(3, 22), 19, COPY(3, 22), 's','a', COPY(17, 23),
	29, 'c','h','a','c', COPY(3, 43), '0','-','p','o','l','y','1','3',
	'0','5','@','o','p','e','n', COPY(3, 194), '.','c','o','m',
	COPY(17, 33), COPY(16, 33), COPY(11, 127), 4, 'n','o','n','e', COPY(8, 8),
	/* I_S ends with 13 zeros. K_S begins with 3. */
	COPY(16, 151), 104, COPY(26, 130), 8, COPY(11, 165), 65, 4,
	/* Host point, Q_S and signature prefix. Both points get filled
	 * before use. The two length bytes are patched after signing. */
	COPY(6, 57), COPY(29, 1), COPY(29, 1), COPY(13, 69),
	COPY(29, 1), COPY(29, 1), COPY(29, 177)
};

static void unpack(void)
{
	const uint8_t *p = packed;
	uint8_t *d = W(ONE) + FE - 1;

	do {
		uint8_t n = (uint8_t)(*p++ + 53);
		if (n < 27) {
			unsigned delta = *p++;
			n += 3;
			do {
				*d = *(d - delta);
				d++;
			} while (--n);
		} else
			*d++ = p[-1];
	} while (p < packed + sizeof packed);
}

static const uint8_t *fm;	/* the modulus in use */

/*
 * d = a + b - m (neg = 0) or d = a - b (neg = 0xff), plus m if that is
 * negative; mask = 0 takes b as zero.  For a and b below m the result is
 * a + b or a - b modulo m, below m; a may be anything below 2^256 if the
 * true sum stays below 2^256 + m.  d may be a or b.
 *
 * Both are one addition: a + (255 - m) + b + 1 is a + b - m + 2^256, and
 * a + (255 - b) + 1 is a - b + 2^256, a byte at a time with the carry in c
 * (at most 2).  The carry out of the top byte is the 2^256: it is missing
 * exactly when the true value is negative, and then m is added back -
 * always added, under a mask, so the work done does not depend on the
 * numbers. The zero modulus requests plain addition modulo 2^256.
 */
static void fp_add(const uint8_t *a, const uint8_t *b, unsigned mask,
		   unsigned neg, uint8_t *d)
{
	const uint8_t *m = fm;
	unsigned c;
	int i;

	for (;;) {
		c = 1;
		for (i = FE - 1; i >= 0; i--) {
			c += a[i] + ((b[i] & mask) ^ neg) + ((m[i] | neg) ^ 0xffu);
			d[i] = (uint8_t)c;
			c >>= 8;
		}
		/* All three moduli are odd. With the zero modulus this
		 * pass was either plain addition or the masked correction. */
		if (!m[FE - 1])
			break;
		mask = 0u - !c;
		neg = 0;
		a = d;
		b = m;
		m = W(ZERO);
	}
}

/* Return an all-ones or zero mask for bit i, counted from the MSB. */
static unsigned bit_mask(const uint8_t *b, unsigned i)
{
	return 0u - (b[i >> 3] >> (7 - (i & 7)) & 1);
}

/*
 * r = a b modulo m, by doubling and adding over the bits of b from the
 * top: r = 2r + (bit ? a : 0).  a must be below m; b may be anything.  r
 * must not be a or b.  The bit only ever becomes fp_add()'s mask.
 */
static void fp_mul(uint8_t *r, const uint8_t *a, const uint8_t *b)
{
	uint8_t i = 0;

	memset(r, 0, FE);
	do {
		fp_add(r, r, ~0u, 0, r);
		fp_add(r, a, bit_mask(b, i), 0, r);
	} while (++i);
}

/*
 * The longer formulas are programs for a small interpreter rather than
 * sequences of calls: an operation costs two bytes, { a << 4 | d,
 * op << 5 | b }. The fifth bit in b reaches the constants. MOD selects
 * the modulus, with MOD(0) reserved for the inversion loop. A zero
 * first byte ends a program (no instruction is D = D op b).
 */
#define ADD(d, a, b) (a) << 4 | (d), 0 << 5 | (b)
#define SUB(d, a, b) (a) << 4 | (d), 1 << 5 | (b)
#define MUL(d, a, b) (a) << 4 | (d), 2 << 5 | (b)
#define MOD(b) 0xff, (3 << 5) | (b)
#define INV    SUB(SX, ZERO, ONE), ADD(SX, SX, SX), ADD(T0, Z1, ZERO), MOD(0)
#define END          0

static void run(const uint8_t *ip);

/*
 * T0 = Z1^(m-2), which is 1/Z1 for a prime m (Fermat), by squaring and
 * multiplying over the bits of m - 2 from the top; Y2 is scratch.  INV forms
 * the exponent in SX by doubling -1 modulo m, and copies Z1 to T0
 * for its leading bit, which is always set.  The
 * exponent is public, so choosing by its bits gives nothing away.
 */
static const uint8_t inv_prog[] = {
	MUL(Y2, T0, T0),		/* a clear bit: square */
	ADD(T0, Y2, ZERO),
	END,
	MUL(Y2, T0, T0),		/* a set bit: square and multiply */
	MUL(T0, Y2, Z1),
	END
};

static void fp_inv(void)
{
	uint8_t i = 1;

	do {
		run(inv_prog + (bit_mask(W(SX), i) & 5));
	} while (++i);
}

static void run(const uint8_t *ip)
{
	for (; ip[0]; ip += 2) {
		uint8_t *d = W(ip[0] & 15);
		const uint8_t *a = slot + 2 * (ip[0] & 240), *b = W(ip[1] & 31);
		unsigned op = ip[1] >> 5;

		if (op == 2)
			fp_mul(d, a, b);
		else if (op > 2) {
			if (ip[1] == (3 << 5))
				fp_inv();
			else
				fm = b;
		} else
			fp_add(a, b, ~0u, (0u - op) & 0xff, d);
	}
}

/* ---- P-256 ---- */

static const uint8_t base_point[2 * FE] = {
	0x6b, 0x17, 0xd1, 0xf2, 0xe1, 0x2c, 0x42, 0x47,
	0xf8, 0xbc, 0xe6, 0xe5, 0x63, 0xa4, 0x40, 0xf2,
	0x77, 0x03, 0x7d, 0x81, 0x2d, 0xeb, 0x33, 0xa0,
	0xf4, 0xa1, 0x39, 0x45, 0xd8, 0x98, 0xc2, 0x96,
	0x4f, 0xe3, 0x42, 0xe2, 0xfe, 0x1a, 0x7f, 0x9b,
	0x8e, 0xe7, 0xeb, 0x4a, 0x7c, 0x0f, 0x9e, 0x16,
	0x2b, 0xce, 0x33, 0x57, 0x6b, 0x31, 0x5e, 0xce,
	0xcb, 0xb6, 0x40, 0x68, 0x37, 0xbf, 0x51, 0xf5
};

/* One step of the ladder in projective coordinates (x = X/Z, y = Y/Z):
 * R = 2R in place (dbl-1998-cmo-2 with a = -3; each coordinate is
 * overwritten after its last use), then S = R + P for the affine P
 * (add-1998-cmo-2 with Z2 = 1). */
static const uint8_t step_prog[] = {
	MUL(T0, X1, X1),		/* XX */
	MUL(T1, Z1, Z1),		/* ZZ */
	SUB(T1, T0, T1),
	ADD(T2, T1, T1),
	ADD(T2, T2, T1),		/* w = 3 (XX - ZZ) */
	MUL(T3, Y1, Z1),
	ADD(T3, T3, T3),		/* s = 2 Y Z */
	MUL(T1, T3, T3),		/* ss */
	MUL(Z1, T3, T1),		/* Z3 = s^3 */
	MUL(T1, Y1, T3),		/* R = Y s */
	MUL(SZ, T1, T1),		/* RR */
	MUL(T0, X1, T1),
	ADD(T0, T0, T0),		/* B = 2 X R */
	MUL(T1, T2, T2),
	SUB(T1, T1, T0),
	SUB(T1, T1, T0),		/* h = w^2 - 2B */
	MUL(X1, T1, T3),		/* X3 = h s */
	SUB(T0, T0, T1),
	MUL(T1, T2, T0),
	ADD(SZ, SZ, SZ),
	SUB(Y1, T1, SZ),		/* Y3 = w (B - h) - 2 RR */
	MUL(T0, Y2, Z1),
	SUB(T0, T0, Y1),		/* u = y2 Z1 - Y1 */
	MUL(T1, T0, T0),		/* uu */
	MUL(T2, X2, Z1),
	SUB(T2, T2, X1),		/* v = x2 Z1 - X1 */
	MUL(T3, T2, T2),		/* vv */
	MUL(SX, T2, T3),		/* vvv */
	MUL(SY, T3, X1),		/* R = vv X1 */
	MUL(T3, T1, Z1),
	SUB(T3, T3, SX),
	SUB(T3, T3, SY),
	SUB(T3, T3, SY),		/* A = uu Z1 - vvv - 2R */
	MUL(SZ, SX, Z1),		/* Z3 = vvv Z1 */
	MUL(T1, SX, Y1),		/* vvv Y1 */
	MUL(SX, T2, T3),		/* X3 = v A */
	SUB(SY, SY, T3),		/* R - A */
	MUL(T2, T0, SY),
	SUB(SY, T2, T1),		/* Y3 = u (R - A) - vvv Y1 */
	END
};

/* back to affine: x = X/Z, y = Y/Z, into the P slots */
static const uint8_t affine_prog[] = {
	INV,
	MUL(X2, X1, T0),
	MUL(Y2, Y1, T0),
	END
};

/*
 * ECDSA modulo n, with the nonce k in K, [k]G in X2 Y2, the message hash
 * z in X1 and the key in D: r = x mod n and s = (z + r d) / k, left in
 * X2 Y2.  x and z are only below 2^256 < 2n; they go in where fp_add()
 * and fp_mul() take such numbers.
 */
static const uint8_t ecdsa_prog[] = {
	MOD(ORDER),
	ADD(Z1, K, ZERO),
	INV,				/* T0 = 1/k */
	MUL(T1, D, X2),			/* r d */
	ADD(T1, X1, T1),		/* z + r d */
	MUL(Y2, T0, T1),		/* s */
	ADD(X2, X2, ZERO),		/* r */
	END
};

/*
 * (X2, Y2) = [K] P for the point P = x || y at pt, by double-and-add on
 * K + n.  For K in [2^224, 2^256 - 2^224),
 * which is what keygen() draws, K + n has bit 256 set: R = P stands for
 * that bit, and for each of the 256 below it R = 2R, then R = R + P if
 * the bit is set - computed always and kept under a mask, so neither the
 * instructions executed nor the addresses touched depend on the scalar.
 *
 * The formulas fail only where the addition meets R = P, R = -P or the
 * point at infinity, that is where the bits of K + n read so far, m, have
 * 2m = 0 or +-1 modulo n.  With K + n in [2^256, 2n) m is never a
 * multiple of n and is (n +- 1)/2 only for the last step of K + n = 2n - 2
 * or 2n - 1, whose bit is clear, so that the failed sum is dropped.
 * (v31-trim's p256.c has the long form of this argument.)
 */
static const uint8_t start_prog[] = {
	MOD(ZERO),			/* plain addition modulo 2^256 */
	ADD(KN, K, ORDER),
	ADD(X1, X2, ZERO),
	ADD(Y1, Y2, ZERO),
	ADD(Z1, ZERO, ONE),
	MOD(PRIME),
	END
};

static void smult(const uint8_t *pt)
{
	uint8_t i = 0;
	unsigned j, keep;

	memcpy(W(X2), pt, 2 * FE);
	run(start_prog);
	do {
		run(step_prog);
		keep = bit_mask(W(KN), i);
		for (j = 3 * FE; j--;)
			W(X1)[j] ^= (uint8_t)((W(X1)[j] ^ W(SX)[j]) & keep);
	} while (++i);
	run(affine_prog);
}

/*
 * A key pair: a scalar in K and [K]G in X2 Y2.  The scalar is 32 random
 * bytes, drawn again while their first four are all zeros or all ones:
 * what is kept lies in [2^224, 2^256 - 2^224), below n, and is uniform
 * there - one part in 2^31 short of uniform over [1, n), and with no
 * fixed bits, which an ECDSA nonce must not have.
 */
static void keygen(void)
{
	do
		rng_bytes(W(K), FE);
	while ((uint32_t)(get32(W(K)) + 1) < 2);
	smult(base_point);
}

/* ---- SHA-256 (FIPS 180-4) ---- */

#include <math.h>
#include <float.h>
#if DBL_MANT_DIG < 53
#error "SHA constant generation requires a double with at least 53 significant bits"
#endif
/* Negative i generates the 64 SHA round constants from cube roots.
 * Starting at x = q, x = sqrt(q / x) halves and negates the error
 * in the exponent relative to 1/3. At i = 0 restart the prime list.
 * Two updates (q -> 1 -> sqrt(q)) give each of the eight IV words.
 * The low word after scaling by 2^32 is the fractional part. */
static uint32_t sha_k[72];

static void init_tables(void)
{
	int q = 1, i = -64, d;
	uint8_t k;
	double x;

	unpack();
	do {
		do {
			q++;
			for (d = q - 1; q % d; d--)
				;
		} while (d > 1);
		x = q;
		k = i < 0 ? 99 : 2;
		do
			x = sqrt(q / x);
		while (--k);
		k = 32;
		do
			x += x;
		while (--k);
		sha_k[64 + i++] = (uint32_t)(int64_t)x;
		if (i == 0)
			q = 1;
	} while (i < 8);
}

#define ROR(x, n) ((uint32_t)((x) >> (n) | (x) << (32 - (n))))
#define CH(x, y, z) ((z) ^ ((x) & ((y) ^ (z))))
#define MAJ(x, y, z) (((x) & (y)) ^ (((x) ^ (y)) & (z)))
/* the three rotations of each function as one chain:
 * ROR(x,a) ^ ROR(x,b) ^ ROR(x,c) = ROR(ROR(ROR(x, c-b) ^ x, b-a) ^ x, a) */
#define EP0(x) ROR(ROR(ROR(x, 9) ^ (x), 11) ^ (x), 2)
#define EP1(x) ROR(ROR(ROR(x, 14) ^ (x), 5) ^ (x), 6)
#define SIG0(x) (ROR(ROR(x, 11) ^ (x), 7) ^ ((x) >> 3))
#define SIG1(x) (ROR(ROR(x, 2) ^ (x), 17) ^ ((x) >> 10))

/* Shared storage, in lifetime order:
 * - Hash the identification strings and I_C in 320-byte chunks. The two
 *   version strings and I_C length fit in the first chunk (280 bytes).
 * - The prefix holds the SHA working words, or a cleartext packet
 *   between hash calls. Even a 70-byte ECDH_INIT with 255 padding bytes
 *   fits. The transcript tail follows it. A larger second packet can
 *   overwrite the tail, but is rejected before that tail is used.
 * - After the KDF, packets can use the entire array. Allow 4 bytes for
 *   length, up to 12 for padding and its length, and 16 for the tag.
 * Access the declared word array through its unsigned char representation
 * for byte I/O. No unaligned word casts or aliasing between live values. */
#define CHUNK 320
#define PREFIX (4 * (72 + 64))
#define HASH_SPACE (PREFIX + CHUNK + HELLO_LEN + 2 * POINT_LEN + \
		   (4 + FE + 1) + FE + (1 + FE) + 72)
#define PACKET_SPACE (NANOSSH_BUFFERED_MAX + 32)
#define SPACE (PACKET_SPACE > HASH_SPACE ? PACKET_SPACE : HASH_SPACE)
static uint32_t arena[(SPACE + 3) / 4];
#define pkt ((unsigned char *)&arena)
#define hb (pkt + PREFIX)

/* With out == NULL process a whole number of unpadded SHA blocks.
 * Otherwise finish the message in place and reset the byte count.
 * Only the exchange hash needs more than one call. Its partial state
 * must survive packet I/O and curve arithmetic between calls. */
static size_t hashed;

static void sha256(uint8_t *out, uint8_t *m, size_t len)
{
	static uint32_t st[8];
	uint32_t *v = arena, *w = arena + 72, *s, t1, t2;
	uint8_t *end = m + len;
	unsigned i;

	if (!hashed)
		memcpy(st, sha_k + 64, sizeof st);
	hashed += len;
	if (out) {
		end = m + ((len + 72) & ~(size_t)63);
		memset(m + len, 0, (size_t)(end - m) - len);
		m[len] = 0x80;
		put32(end - 4, (uint32_t)hashed << 3);
		hashed = 0;
	}
	do {
		for (i = 0; i < 16; i++)
			w[i] = get32(m + 4 * i);
		for (; i < 64; i++)
			w[i] = SIG1(w[i - 2]) + w[i - 7] + SIG0(w[i - 15]) +
			       w[i - 16];
		/* a..h are a window that slides down v: each round writes
		 * the new a below it and adds into d, the new e */
		s = v + 64;
		memcpy(s, st, sizeof st);
		for (i = 0; i < 64; i++, s--) {
			t1 = s[7] + EP1(s[4]) + CH(s[4], s[5], s[6]) +
			     sha_k[i] + w[i];
			t2 = EP0(s[0]) + MAJ(s[0], s[1], s[2]);
			s[3] += t1;
			s[-1] = t1 + t2;
		}
		/* Output may overlap padding needed by the last block. */
		m += 64;
		for (i = 0; i < 8; i++) {
			st[i] += s[i];
			if (m == end && out)
				put32(out + 4 * i, st[i]);
		}
	} while (m < end);
}

/* ---- chacha20-poly1305@openssh.com ----
 * A direction has a 64-byte key K_2 || K_1 and uses the packet's sequence
 * number as the nonce.  The packet length is encrypted with K_1, block 0;
 * the rest of the packet with K_2 from block 1; the Poly1305 key is the
 * first half of K_2's block 0, and the tag covers the encrypted length and
 * the encrypted rest. */

static uint32_t seq;	/* packets sent, which is also packets received
			 * when one is: the two sides take turns */

/* XOR the len bytes at buf with the keystream of key from block ctr. */
static void chacha(uint8_t *buf, size_t len, uint32_t ctr, const uint8_t *key)
{
	/* A quarter round is four steps a += b; d = rol(d ^ a, n) on the
	 * words a b c d, then c d a b, and so on.  Each entry packs the
	 * indices d:c:b:a of a column or diagonal; swapping its bytes
	 * swaps a/c and b/d.  The rotations 16, 12, 8, 7 are used up from
	 * the low end. */
	static const uint16_t qr[8] = {
		0xc840, 0xd951, 0xea62, 0xfb73,
		0xfa50, 0xcb61, 0xd872, 0xe943
	};
	static const uint32_t sigma[4] = {
		0x61707865, 0x3320646e, 0x79622d32, 0x6b206574
	};
	uint32_t st[16], x[16], rot;
	uint8_t nonce[4];
	unsigned i, a;
	uint16_t q;

	memcpy(st, sigma, sizeof sigma);
	for (i = 0; i < 8; i++)
		st[4 + i] = get32le(key + 4 * i);
	st[12] = ctr;
	st[13] = st[14] = 0;

	put32(nonce, seq);
	st[15] = get32le(nonce);
	for (;;) {
		memcpy(x, st, sizeof x);
		for (i = 0u - 80; i; i++) {
			q = qr[i & 7];
			for (rot = 0x07080c10; rot; rot >>= 8) {
				a = q & 15;
				x[a] += x[q >> 4 & 15];
				x[q >> 12] ^= x[a];
				x[q >> 12] = (uint32_t)(x[q >> 12] << (rot & 31) |
					     x[q >> 12] >> (32 - (rot & 31)));
				q = (uint16_t)(q >> 8 | q << 8);
			}
		}
		for (i = 0; i < 64; i++) {
			if (len == 0)
				return;
			len--;
			*buf++ ^= (uint8_t)((x[i >> 2] + st[i >> 2]) >>
					    8 * (i & 3));
		}
		st[12]++;
	}
}

/*
 * Write Poly1305(key, m) over the 16 bytes at tag and return 0 if that is
 * what was there, nonzero otherwise - without stopping at the first
 * difference.  h = (h + block) r modulo 2^130 - 5 for each 16-byte block
 * with a 1 above it, then tag = (h + s) mod 2^128.  Poly1305's numbers are
 * little-endian: byte i of one is byte FE-1-i of a slot.  X2 is h, Y2 is
 * r, T0 is the block.
 */
static const uint8_t poly_prog[] = {
	MOD(POLY),
	ADD(T0, T0, X2),
	MUL(X2, T0, Y2),
	END
};

/* Clear h, r and the one-time key together. The key is generated
 * by XORing the first 32 bytes of the keystream into the zero slot. */
static uint8_t *poly_init(void)
{
	memset(W(X2), 0, 3 * FE);
	return W(K);
}

/* Call poly_init() before every message. */
static unsigned poly1305(uint8_t *tag, const uint8_t *key, const uint8_t *m,
			 size_t len)
{
	uint8_t *h = W(X2), *r = W(Y2), *t = W(T0);
	unsigned i, c = 0;
	uint8_t diff = 0;

	for (i = 16; i--;)
		r[FE - 1 - i] = key[i];
	for (i = 3; i < 16; i += 4) {	/* r &= 0x0ffffffc0ffffffc0ffffffc0fffffff */
		r[FE - 1 - i] &= 15;
		r[FE - 2 - i] &= 252;	/* (byte 16 is zero as it is) */
	}
	while (len) {
		uint8_t *end = t + FE;

		memset(t, 0, FE);
		do {
			*--end = *m++;
		} while (--len && end != t + FE - 16);
		*--end = 1;
		run(poly_prog);
	}
	for (i = 0; i < 16; i++) {
		c += h[FE - 1 - i] + key[16 + i];
		diff |= tag[i] ^ (uint8_t)c;
		tag[i] = (uint8_t)c;
		c >>= 8;
	}
	return diff;
}

/* ---- packets ---- */

static NANOSSH_JMP_BUF dead;

/* Give the connection up, from wherever that turns out to be necessary. */
static void die(void)
{
	NANOSSH_LONGJMP(dead);
}

/* Read (wr = 0) or write exactly n bytes. */
static void xio(int wr, uint8_t *b, size_t n)
{
	int r;

	while (n) {
		r = wr ? net_write(b, (unsigned)n) : net_read(b, (unsigned)n);
		if (r <= 0)
			die();
		b += r;
		n -= (unsigned)r;
	}
}

/* All packets share this buffer.  A packet
 * is uint32 length, byte padding length, payload, padding, and once the
 * keys are in use a 16-byte tag; the length counts what is between it and
 * the tag.  The largest packet sent is a service request echoed, which
 * can come out 11 bytes longer than it came in. */
#define PAY (pkt + 5)

/* K_2 || K_1 in each direction. After signing, the ladder slots
 * X1, Y1, Z1 and SX are free until the next connection. Poly1305
 * uses only X2, Y2, K and T0. */
#define keys W(X1)

static void protect(const uint8_t *key, uint32_t n, unsigned dec)
{
	unsigned i;

	for (i = 0; i < 2; i++) {
		if (i == dec)
			chacha(pkt + 4, n, 1, key);
		if (!i) {
			uint8_t *pk = poly_init();

			chacha(pkt, 4, 0, key + FE);
			chacha(pk, FE, 0, key);
			if (poly1305(pkt + 4 + n, pk, pkt, 4 + n) && dec)
				die();
		}
	}
}

/* Send the packet whose payload, n bytes, is at PAY.  The length is the
 * smallest that leaves 4 bytes of padding and makes what is encrypted -
 * everything before the keys are in use, when nothing is, and all but the
 * length after - a multiple of 8.  The first three packets (KEXINIT, the
 * key exchange reply, NEWKEYS) go out in the clear, the rest encrypted. */
static void send_packet(size_t n)
{
	unsigned a = seq < 3 ? 4 : 0;
	uint32_t pktlen = (((uint32_t)n + 12 + a) & ~(uint32_t)7) - a;
	size_t total = 4 + pktlen;

	put32(pkt, pktlen);
	pkt[4] = (uint8_t)(pktlen - 1 - n);
	/* Clear all 4..11 possible padding bytes in one fixed-size store.
	 * Only the selected padding is sent. The tag overwrites any excess. */
	memset(PAY + n, 0, 11);
	if (!a) {
		protect(keys + 2 * FE, pktlen, 0);
		total += 16;
	}
	xio(1, pkt, total);
	seq++;
}

static size_t payload_size(uint32_t n)
{
	n -= 1 + pkt[4];
	if (n >> 31)
		die();
	return n;
}

/* Read the four-byte length plus the first body byte. The latter is
 * encrypted after NEWKEYS and stays untouched until tag verification. */
static uint32_t packet_length(void)
{
	uint32_t n;

	xio(0, pkt, 5);
	if (seq >= 3)
		chacha(pkt, 4, 0, keys + FE);
	n = get32(pkt);
	if (n - 1 > MAXPKT - 1)
		die();
	return n;
}

static size_t recv_packet(void)
{
	unsigned enc = seq >= 3 ? 16 : 0;
	uint32_t n;

	n = packet_length();
#if NANOSSH_BUFFERED_MAX < NANOSSH_MAXPKT
	if (n > NANOSSH_BUFFERED_MAX)
		die();
#endif
	xio(0, PAY, n - 1 + enc);
	if (enc)
		protect(keys, n, 1);
	return payload_size(n);
}

/* Write the 32-byte number at d as an mpint at b; returns its end.
 * Leading zero bytes go, but not the last byte, and a number with its top
 * bit set gets a zero byte in front. */
static uint8_t *put_mpint(uint8_t *b, const uint8_t *d)
{
	unsigned n = FE, z;

	while (n > 1 && !*d)
		d++, n--;
	z = *d >> 7;
	put32(b, n + z);
	b[4] = 0;
	return append(b + 4 + z, d, n);
}

/* ---- the connection ---- */

/* The exchange hash covers V_C, V_S, I_C, I_S, K_S, Q_C, Q_S as strings
 * and K as an mpint. Only the unfinished chunk and the fields after
 * I_C need to stay in memory. Keep K and H together for key derivation,
 * which appends 33 or 32 bytes plus up to 72 bytes of SHA padding. */
static void serve(void)
{
	uint8_t *p, *q, *t, *h, *k, chan[4];
	const uint8_t *m;
	size_t n;
	unsigned i, diff, pad;

	seq = 0;
	hashed = 0;	/* a previous client may have left mid-chunk */

	/* The ephemeral key pair, first: part of its public point is the
	 * cookie of our KEXINIT (random, ours, and public anyway). */
	keygen();

	/* Version exchange.  V_C is the client's line without its CR LF;
	 * the line is at most 255 bytes.  (A line with no CR in front of
	 * the LF, or of one byte, gives a V_C the client disagrees with.) */
	xio(1, version + 4, 17);
	p = hb + 4;
	do {
		if (p == hb + 4 + 255)
			die();
		xio(0, p, 1);
	} while (*p++ != '\n');
	if (p == hb + 5)
		die();
	p -= 2;
	put32(hb, (uint32_t)(p - hb - 4));

	/* I_C is a string in the transcript. Save the padding count before
	 * SHA reuses the packet header, and discard that padding where
	 * I_S + K_S (277 bytes) will overwrite it. */
	n = payload_size(packet_length());
	pad = pkt[4];
	p = append(p, version, 19);
	put32(p, (uint32_t)n);
	p += 4;
	while (n >= (size_t)(hb + CHUNK - p)) {
		size_t take = (size_t)(hb + CHUNK - p);

		xio(0, p, take);
		n -= take;
		sha256(NULL, hb, CHUNK);
		p = hb;
	}
	xio(0, p, n);
	p += n;
	xio(0, p, pad);
	memcpy(p, hello, HELLO_LEN);
	memcpy(p + 5, W(X2), 16);
	memcpy(KS + KS_LEN + 5, W(X2), 2 * FE);
	memcpy(PAY, p + 4, KEXINIT_LEN);
	p += HELLO_LEN;
	send_packet(KEXINIT_LEN);

	/* KEX_ECDH_INIT: byte 30, then the client's public point as string
	 * Q_C = 04 || x || y.  The transcript continues with K_S, Q_C and
	 * our Q_S. Check the payload size before using the transcript.
	 * A longer packet can overlap hb, but is discarded here.
	 * As in v33 the peer point itself is not validated. */
	if (recv_packet() != 1 + POINT_LEN)
		die();

	smult(PAY + 6);
	p = append(p, PAY + 1, POINT_LEN);
	p = append(p, KS + KS_LEN, POINT_LEN);
	h = put_mpint(p, W(X2));
	sha256(h, hb, (size_t)(h - hb));

	/* The signature over H: a nonce and its point, then SHA-256(H)
	 * where the ECDSA program wants it (the multiplication uses that
	 * slot, so not before). */
	keygen();
	sha256(W(X1), h, FE);
	run(ecdsa_prog);

	/* Derive before receiving NEWKEYS, which can overwrite hb.
	 * The keys (RFC 4253 7.2), 'C' for client to server and 'D' for
	 * server to client: K_2 = HASH(K || H || letter || session id) and
	 * K_1 = HASH(K || H || K_2).  The session id is H: there is no
	 * second key exchange.  The cipher needs nothing else. */
	n = (size_t)(h - p) + 2 * FE + 1;
	/* Even iterations produce K_2 from the letter and session
	 * ID. Odd iterations use that K_2 to produce K_1. */
	k = keys;
	for (i = 0; i < 4; i++) {
		if (i & 1)
			memcpy(h + FE, k - FE, FE);
		else {
			h[FE] = (uint8_t)('C' + (i >> 1));
			memcpy(h + FE + 1, h, FE);
		}
		sha256(k, p, n - (i & 1));
		k += FE;
	}

	/* KEX_ECDH_REPLY: K_S, Q_S, and the signature blob, string
	 * "ecdsa-sha2-nistp256" then string (mpint r, mpint s), as a
	 * string.  The blob begins as K_S does - a length, the name, a
	 * length - so its first 31 bytes are copied from there, and the
	 * low bytes of the two lengths, which depend on r and s, are set
	 * afterwards (both are below 256). */
	*PAY = 31;
	q = append(PAY + 1, KS, REPLY_LEN);
	t = q - SIG_HEAD;
	q = put_mpint(put_mpint(q, W(X2)), W(Y2));
	n = (size_t)(q - PAY);
	t[3] = (uint8_t)(n - (1 + KS_LEN + POINT_LEN + 4));
	t[30] = (uint8_t)(n - (1 + REPLY_LEN));
	send_packet(n);

	/* NEWKEYS: the client's arrives as soon as it has our reply, and
	 * being a bare type byte it is sent straight back.  (From here on
	 * each packet is taken for what the protocol says comes next; a
	 * client that sends something else gets nowhere.) */
	recv_packet();
	send_packet(1);

	/* SERVICE_REQUEST -> SERVICE_ACCEPT: the same payload, type + 1 */
	n = recv_packet();
	PAY[0]++;
	send_packet(n);

	/* USERAUTH_REQUEST: the payload is compared with the one that is
	 * acceptable as a whole, in constant time.  Anything else gets
	 * USERAUTH_FAILURE - methods that can continue: "password"; no
	 * partial success. Increment the type to 52 on success. */
	for (;;) {
		n = recv_packet();
		diff = (unsigned)(n ^ AUTH_LEN);
		for (i = AUTH_LEN; i--;)
			diff |= PAY[i] ^ auth[i];
		memcpy(PAY, failure, 14);
		if (!diff)
			break;
		send_packet(14);
	}
	PAY[0]++;
	send_packet(1);

	/* CHANNEL_OPEN "session": byte 90, the string, then the client's
	 * channel number, which our messages have to carry: confirm, say
	 * hello, close. */
	if (recv_packet() < 16)
		die();
	memcpy(chan, PAY + 12, 4);
	m = session;
	do {
		memcpy(PAY, m + 1, *m);
		memcpy(PAY + 1, chan, 4);
		send_packet(*m);
		m += 1 + *m;
	} while (m < session + SESSION_LEN);

	/* Then read and drop whatever the client still sends until it
	 * closes the connection: closing first could cost it the data. */
	for (;;)
		xio(0, pkt, 64);
}

/* ---- the interface (nanossh.h) ---- */

static const uint8_t host_prog[] = {
	ADD(D, K, ZERO),
	END
};

static void host_key(void)
{
	keygen();
	run(host_prog);
	memcpy(KS + KS_LEN - 2 * FE, W(X2), 2 * FE);
}

void nanossh_init(void)
{
	init_tables();
	host_key();
#ifdef NANOSSH_ENTER
	NANOSSH_ENTER();
#endif
}

void nanossh_serve(void)
{
	if (!NANOSSH_SETJMP(dead))
		serve();
}
