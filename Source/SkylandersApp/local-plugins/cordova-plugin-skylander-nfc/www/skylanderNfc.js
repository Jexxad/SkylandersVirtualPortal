var exec = require('cordova/exec');

/**
 * Errors are passed to error callbacks as { code, message }. Codes:
 *   NO_NFC, NFC_DISABLED, MIFARE_UNSUPPORTED, CANCELLED
 * Retryable problems (NOT_A_SKYLANDER, AUTH_FAILED, TAG_LOST, READ_FAILED)
 * don't end the scan; they arrive on the success callback as
 * { retry: true, code, message } so the UI can say "try again".
 */
module.exports = {
    /** Calls success with { supported, enabled, mifareClassic }. */
    getStatus: function (success, error) {
        exec(success, error, 'SkylanderNfc', 'getStatus', []);
    },

    /**
     * Waits for a figure to be tapped and reads it. On success the callback
     * receives { uid: 'AABBCCDD', data: '<base64 of 1024 bytes>' } and the
     * scan ends. Call stopScan() to cancel.
     */
    startScan: function (success, error) {
        exec(success, error, 'SkylanderNfc', 'startScan', []);
    },

    stopScan: function (success, error) {
        exec(success || function () {}, error || function () {}, 'SkylanderNfc', 'stopScan', []);
    },

    openSettings: function (success, error) {
        exec(success || function () {}, error || function () {}, 'SkylanderNfc', 'openSettings', []);
    }
};
