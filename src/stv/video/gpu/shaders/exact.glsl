// The GPU renderer's exact float division, shared by its kernels (included). Ours. As VF1-VF3 Recomp's GPU renderers:
// a GPU's division may be within 2.5 ulp, so divisions that must come out the same on Metal, Vulkan and Direct3D 12
// are rounded exactly here (with `precise` sums around them: no fused multiply-adds). Float-to-integer conversions are
// clamped first everywhere (a GPU's out-of-range conversion is undefined; x86's gives the most negative integer).
#ifndef STV_GPU_EXACT_GLSL
#define STV_GPU_EXACT_GLSL

// a / b rounded as IEEE single division does (a GPU's divide may be within 2.5 ulp); as VF1 Recomp's gpu3d.hlsl
float fdiv(float a, float b)
{
	const uint ua = floatBitsToUint(a), ub = floatBitsToUint(b);
	const uint sign = (ua ^ ub) & 0x80000000u;
	int ea = int((ua >> 23) & 0xffu), eb = int((ub >> 23) & 0xffu);
	uint ma = ua & 0x7fffffu, mb = ub & 0x7fffffu;
	if (ea == 255 || eb == 255)
	{
		if (ea == 255 && ma != 0u) return uintBitsToFloat(ua | 0x00400000u);
		if (eb == 255 && mb != 0u) return uintBitsToFloat(ub | 0x00400000u);
		if (ea == 255 && eb == 255) return uintBitsToFloat(0xffc00000u);
		if (ea == 255) return uintBitsToFloat(sign | 0x7f800000u);
		return uintBitsToFloat(sign);
	}
	if (eb == 0 && mb == 0u)
	{
		if (ea == 0 && ma == 0u) return uintBitsToFloat(0xffc00000u);
		return uintBitsToFloat(sign | 0x7f800000u);
	}
	if (ea == 0 && ma == 0u) return uintBitsToFloat(sign);
	if (ea == 0) { const int sh = 23 - findMSB(ma); ma <<= sh; ea = 1 - sh; } else ma |= 0x800000u;
	if (eb == 0) { const int sh = 23 - findMSB(mb); mb <<= sh; eb = 1 - sh; } else mb |= 0x800000u;
	int e = ea - eb + 127;
	if (ma < mb) { ma <<= 1; e--; }
	uint q = 0u, r = ma;
	for (int i = 0; i < 26; i++)
	{
		q <<= 1;
		if (r >= mb) { r -= mb; q |= 1u; }
		r <<= 1;
	}
	bool sticky = r != 0u;
	if (e <= 0)
	{
		const int sh = 1 - e;
		if (sh >= 26) { sticky = sticky || q != 0u; q = 0u; }
		else { sticky = sticky || (q & ((1u << sh) - 1u)) != 0u; q >>= sh; }
		e = 0;
	}
	uint m = q >> 2;
	const bool g = (q & 2u) != 0u, rest = (q & 1u) != 0u || sticky;
	if (g && (rest || (m & 1u) != 0u)) m++;
	if (e == 0) return uintBitsToFloat(sign | m);
	if (m == 0x1000000u) { m >>= 1; e++; }
	if (e >= 255) return uintBitsToFloat(sign | 0x7f800000u);
	return uintBitsToFloat(sign | (uint(e) << 23) | (m & 0x7fffffu));
}

#endif
