var exec = require('cordova/exec');

/**
 * Errors are passed to error callbacks as { code, message }. Codes:
 *   NO_NFC, NFC_DISABLED, MIFARE_UNSUPPORTED, CANCELLED,
 *   NO_FIGURE, UID_MISMATCH, BAD_DATA, TAG_LOST, WRITE_FAILED
 * Retryable read problems (NOT_A_SKYLANDER, AUTH_FAILED, TAG_LOST,
 * READ_FAILED) don't end a scan; they arrive on the success callback as
 * { event: 'retry', retry: true, code, message }.
 */
module.exports = {
    /** Calls success with { supported, enabled, mifareClassic }. */
    getStatus: function (success, error) {
        exec(success, error, 'SkylanderNfc', 'getStatus', []);
    },

    /**
     * One-shot read. Success receives { uid: 'AABBCCDD', data: '<base64 of
     * 1024 bytes>', remapped } and the scan ends. Call stopScan() to cancel.
     *
     * knownFigures (optional) maps "charId:variant" to the block 0 (hex) of
     * each dump the app ships. It lets the reader open cards that were written
     * from one of those dumps but kept their own UID; such reads come back
     * with remapped: true and the dump's original block 0.
     */
    startScan: function (success, error, knownFigures) {
        exec(success, error, 'SkylanderNfc', 'startScan', knownFigures ? [knownFigures] : []);
    },

    stopScan: function (success, error) {
        exec(success || function () {}, error || function () {}, 'SkylanderNfc', 'stopScan', []);
    },

    /**
     * Live portal mode. onEvent is called repeatedly with:
     *   { event: 'ready' }
     *   { event: 'placed', uid, data, remapped }   figure read and still on the phone
     *   { event: 'removed', uid }        figure taken off the phone
     *   { event: 'retry', code, message }
     * Runs until stopLive() or a fatal error (error callback).
     */
    startLive: function (onEvent, error, knownFigures) {
        exec(onEvent, error, 'SkylanderNfc', 'startLive', knownFigures ? [knownFigures] : []);
    },

    stopLive: function (success, error) {
        exec(success || function () {}, error || function () {}, 'SkylanderNfc', 'stopLive', []);
    },

    /**
     * Writes a 1024-byte save (base64) to the figure currently on the phone
     * in live mode. Only changed data blocks in sectors 1-15 are written.
     * Success receives { written: <blocks written> }.
     */
    writeFigure: function (uid, base64Data, success, error) {
        exec(success, error, 'SkylanderNfc', 'writeFigure', [uid, base64Data]);
    },

    openSettings: function (success, error) {
        exec(success || function () {}, error || function () {}, 'SkylanderNfc', 'openSettings', []);
    }
};
