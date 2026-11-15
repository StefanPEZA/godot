def can_build(env, platform):
    return True


def configure(env):
    pass


def get_doc_classes():
    return [
        "Sequence",
        "SequenceTrack",
        "SequenceCameraCutTrack",
        "SequenceAnimationTrack",
        "SequenceAudioTrack",
        "SequenceSubSequenceTrack",
        "SequenceEventTrack",
        "SequenceClip",
        "SequenceCameraCutClip",
        "SequenceAnimationClip",
        "SequenceAudioClip",
        "SequenceSubSequenceClip",
        "SequencePlayer",
    ]


def get_doc_path():
    return "doc_classes"
