// V10 Custom expression (excerpt)
float c1 = saturate(C1.r);
float c2 = saturate(C2.r);
float net = pow(saturate(c1 * 0.78 + c2 * 0.56), 1.25);
float t = saturate(1.0 - Depth / max(MaxDepth * 10.0, 1.0));
float val = 1.0 + net * CausticIntensity * (0.18 + 0.82 * t) * 0.34;
return clamp(val, 0.82, 1.95);

// V10 Custom expression (excerpt)
float dist = saturate(PD / 22000.0);
float3 a = N1 * 2.0 - 1.0;
float3 b = N2 * 2.0 - 1.0;
float3 c = N3 * 2.0 - 1.0;
float2 xy = (a.xy * 0.85 + b.xy * 0.55 + c.xy * 0.20 * (1.0 - dist * 0.88)) * (WaveStrength * (1.42 - 0.42 * dist));
float z = sqrt(saturate(1.0 - dot(xy, xy))); return normalize(float3(xy, max(z, 0.10)));

// V10 Custom expression (excerpt)
float dm = saturate(Depth / max(MaxDepth * 5.0, 1.0));
float3 body = Deep.rgb * 0.22;
float shore = saturate(1.0 - Depth / max(ShoreWidth * 0.42, 1.0));
float breakMask = FO.r * 0.78 + FO.g * 0.52 + SP.r * 0.16;
float island = saturate((breakMask * 2.2 + shore * 0.42 - 0.66) * 3.4);
float edge = pow(shore, 2.2) * saturate(FO.g * 1.45 + FO.r * 0.45);
float foam = saturate(edge * 0.52 + island * shore * 0.46 + pow(shore, 10.0) * 0.38);
float3 base = lerp(body, Shallow.rgb * 0.88, saturate(1.0 - dm) * 0.16);
foam = lerp(0.45 * shore + 0.44 * pow(shore, 2.2), foam, smoothstep(0.5, 0.85, shore));
return lerp(base, Foam.rgb, foam * 0.62);
