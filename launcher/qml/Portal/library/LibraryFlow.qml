pragma Singleton

import QtQuick

// Lets any page ask for the dialogs the shell keeps one of: making an instance,
// copying one and exporting one.
QtObject {
    // preset: {} or { from: "instance", sourceId }
    signal createRequested(var preset)
    signal duplicateRequested(var instance)
    signal exportRequested(var instance)

    function create() {
        createRequested({})
    }

    function duplicate(instance) {
        if (instance)
            duplicateRequested(instance)
    }

    function exportInstance(instance) {
        if (instance)
            exportRequested(instance)
    }
}
