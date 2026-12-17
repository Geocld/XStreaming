    // PeaSyo HUD protection. Both warped taps can hit background
    // beside a fine white stroke. Test stationary ink, not warped agreement.
    vec3 lo = min(s0, s1);
    vec3 hi = max(s0, s1);
    float floorRGB = min(lo.r, min(lo.g, lo.b));
    float spread = max(hi.r, max(hi.g, hi.b)) - floorRGB;
    if (floorRGB >= 0.875 && spread < 0.0625) {
        // Reject isolated moving highlights: require a short connected
        // segment at the same position in both frames, in either direction.
        ivec2 limit = textureSize(prevColor, 0) - 1;
        float support = 0.0;
        for (int axis = 0; axis < 2; ++axis) {
            ivec2 stepPx = axis == 0 ? ivec2(1, 0) : ivec2(0, 1);
            vec3 along = vec3(1.0);
            for (int signum = -1; signum <= 1; signum += 2) {
                ivec2 q = clamp(pix + signum * stepPx, ivec2(0), limit);
                along = min(along, min(texelFetch(prevColor, q, 0).rgb,
                                       texelFetch(nextColor, q, 0).rgb));
            }
            support = max(support, min(along.r, min(along.g, along.b)));
        }
        float stable = textureLod(histTex, uv, 0.0).r;
        float ink = smoothstep(0.35, 0.75, stable) * smoothstep(0.70, 0.90, support);
        result = mix(result, mix(s0, s1, pc.t), ink);
    }
