package com.sketchcad.mvp.api;

public class ApiException extends Exception {
    public enum Kind { NETWORK, LOGIN_EXPIRED, VERSION_CONFLICT, SERVER, PERMISSION, NOT_FOUND, PROTOCOL }

    private final Kind kind;
    private final int httpStatus;
    private final int businessCode;

    public ApiException(Kind kind, String message, int httpStatus, int businessCode) {
        super(message);
        this.kind = kind;
        this.httpStatus = httpStatus;
        this.businessCode = businessCode;
    }

    public Kind kind() { return kind; }
    public int httpStatus() { return httpStatus; }
    public int businessCode() { return businessCode; }

    public static ApiException network(String message) {
        return new ApiException(Kind.NETWORK, message, 0, 6);
    }
    public static ApiException loginExpired(String message) {
        return new ApiException(Kind.LOGIN_EXPIRED, message, 401, 0);
    }
    public static ApiException conflict(String message) {
        return new ApiException(Kind.VERSION_CONFLICT, message, 200, 4);
    }
    public static ApiException permission(String message) {
        return new ApiException(Kind.PERMISSION, message, 200, 3);
    }
    public static ApiException server(String message, int status) {
        return new ApiException(Kind.SERVER, message, status, 7);
    }
}
