#pragma once

#include "equinox/core/UUID.h"
#include "equinox/resources/importers/ModelImporter.h"

namespace Equinox
{
    class Model;

    class ModelViewer
    {
    public:
        void Draw(Model& model);

    private:
        UUID m_LastModelUUID;
        ModelImportSettings m_Settings;
    };
}
