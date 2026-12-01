# SPDX-FileCopyrightText: 2026 ex-rmx contributors
# SPDX-License-Identifier: AGPL-3.0-or-later
"""HTDemucs configured exactly like the architecture demucs.cpp runs.

demucs.cpp hard-codes the shapes of the original 4-source `htdemucs` model,
so we train that same architecture from scratch on freely licensed data.
"""

from fractions import Fraction

from .third_party.demucs.htdemucs import HTDemucs

SOURCES = ["drums", "bass", "other", "vocals"]
SAMPLE_RATE = 44100
SEGMENT = Fraction(39, 5)  # 7.8 s, what demucs.cpp feeds the model

# The 4-source htdemucs release: demucs' conf/config.yaml `htdemucs:` section with
# dconv_mode=3 and bottom_channels=512 (checked tensor by tensor against the
# 533-tensor layout demucs.cpp loads).
HTDEMUCS_KWARGS = dict(
    channels=48,
    channels_time=None,
    growth=2,
    nfft=4096,
    wiener_iters=0,
    end_iters=0,
    wiener_residual=False,
    cac=True,
    depth=4,
    rewrite=True,
    multi_freqs=[],
    multi_freqs_depth=3,
    freq_emb=0.2,
    emb_scale=10,
    emb_smooth=True,
    kernel_size=8,
    stride=4,
    time_stride=2,
    context=1,
    context_enc=0,
    norm_starts=4,
    norm_groups=4,
    dconv_mode=3,
    dconv_depth=2,
    dconv_comp=8,
    dconv_init=1e-3,
    bottom_channels=512,
    t_layers=5,
    t_hidden_scale=4.0,
    t_heads=8,
    t_dropout=0.0,
    t_layer_scale=True,
    t_gelu=True,
    t_emb="sin",
    t_max_positions=10000,
    t_max_period=10000.0,
    t_weight_pos_embed=1.0,
    t_cape_mean_normalize=True,
    t_cape_augment=True,
    t_cape_glob_loc_scale=[5000.0, 1.0, 1.4],
    t_sin_random_shift=0,
    t_norm_in=True,
    t_norm_in_group=False,
    t_group_norm=False,
    t_norm_first=True,
    t_norm_out=True,
    t_weight_decay=0.0,
    t_lr=None,
    t_sparse_self_attn=False,
    t_sparse_cross_attn=False,
    t_mask_type="diag",
    t_mask_random_seed=42,
    t_sparse_attn_window=400,
    t_global_window=100,
    t_sparsity=0.95,
    t_auto_sparsity=False,
    t_cross_first=False,
    rescale=0.1,
)


def build_model() -> HTDemucs:
    return HTDemucs(
        sources=SOURCES,
        audio_channels=2,
        samplerate=SAMPLE_RATE,
        segment=SEGMENT,
        **HTDEMUCS_KWARGS,
    )


def count_parameters(model) -> int:
    return sum(p.numel() for p in model.parameters())
