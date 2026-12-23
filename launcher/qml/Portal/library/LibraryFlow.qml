pragma Singleton

import QtQuick

// Lets any page ask for the dialogs the shell keeps one of: making an instance,
// copying one, exporting one and putting one away.
QtObject {
    // preset: {} or { from: "instance", sourceId }
    signal createRequested(var preset)
    signal duplicateRequested(var instance)
    signal exportRequested(var instance)
    // Asks first: what the archive takes and what it frees.
    signal archiveRequested(var instanceIds)
    // The storage list says itself what became of an archive.
    property bool archivesSaid: false

    function create() {
        createRequested({})
    }

    function duplicate(instance) {
        if (instance)
            duplicateRequested(instance)
    }

    function archive(instanceId) {
        archiveRequested([instanceId])
    }

    function archiveMany(instanceIds) {
        if (instanceIds.length > 0)
            archiveRequested(instanceIds)
    }

    function exportInstance(instance) {
        if (instance)
            exportRequested(instance)
    }
}
