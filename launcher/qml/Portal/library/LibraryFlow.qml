pragma Singleton

import QtQuick

// Lets any page ask for the two dialogs the shell keeps one of: making an
// instance (from nothing, or as a copy of one) and exporting one.
QtObject {
    // preset: {} or { from: "instance", sourceId }
    signal createRequested(var preset)
    signal exportRequested(var instance)

    function create() {
        createRequested({})
    }

    function duplicate(instance) {
        if (instance)
            createRequested({ from: "instance", sourceId: instance.instanceId })
    }

    function exportInstance(instance) {
        if (instance)
            exportRequested(instance)
    }
}
