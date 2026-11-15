def can_build(env, platform):
    return not env["disable_3d"]


def configure(env):
    pass


def get_doc_classes():
    return [
        "VFXSystem",
        "VFXEmitter",
        "VFXBlock",
        "VFXBlockPositionShape",
        "VFXBlockVelocity",
        "VFXBlockLifetime",
        "VFXBlockSize",
        "VFXBlockColor",
        "VFXBlockRotation",
        "VFXBlockForce",
        "VFXBlockDrag",
        "VFXBlockTurbulence",
        "VFXBlockAttract",
        "VFXBlockColorOverLife",
        "VFXBlockSizeOverLife",
        "VFXBlockAngularVelocity",
        "VFXBlockOrientAlongVelocity",
        "VFXBlockCollide",
        "VFXBlockSetAttribute",
        "VFXBlockCustomCode",
        "VFXOperator",
        "VFXOperatorTyped",
        "VFXOperatorConstant",
        "VFXOperatorParameter",
        "VFXOperatorAttribute",
        "VFXOperatorCollision",
        "VFXOperatorTime",
        "VFXOperatorRandom",
        "VFXOperatorBinary",
        "VFXOperatorUnary",
        "VFXOperatorMix",
        "VFXOperatorClamp",
        "VFXOperatorSmoothstep",
        "VFXOperatorRemap",
        "VFXOperatorVector",
        "VFXOperatorCompose",
        "VFXOperatorSplit",
        "VFXOperatorSampleCurve",
        "VFXOperatorSampleGradient",
        "VFXOperatorNoise",
        "VFXOutput",
        "VFXOutputBillboard",
        "VFXOutputMesh",
        "VFXOutputRibbon",
        "VFXInstance3D",
    ]


def get_doc_path():
    return "doc_classes"
