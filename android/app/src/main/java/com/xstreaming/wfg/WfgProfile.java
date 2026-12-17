package com.xstreaming.wfg;

public enum WfgProfile {
    BALANCE(252),
    FAST(180);

    private final int flowShortSide;

    WfgProfile(int flowShortSide) {
        this.flowShortSide = flowShortSide;
    }

    public int flowShortSide() {
        return flowShortSide;
    }

    public static WfgProfile fromProp(String value) {
        return "fast".equals(value) ? FAST : BALANCE;
    }
}
