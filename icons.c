#include <stddef.h>

#include "icons.h"

#define LEN(a) (sizeof(a) / sizeof((a)[0]))

/*
 * The icon set, as SVG documents embedded into the program at compile
 * time; see the svgdata.h rule in the Makefile.
 */
#include "icons/svgdata.h"

/*
 * Mapping of filetype names into icons.
 *
 * TYPE is the name used by the FileIcons resource, SVG is the identifier
 * of the SVG document of the icon, and TINT is the colour family the icon
 * belongs to; see enum Tint in icons.h.
 */
#define TYPES                                          \
	X(executable,  FILE_APP_SVG,       TINT_EXEC    )\
	X(object,      FILE_OBJECT_SVG,    TINT_EXEC    )\
	X(binary,      FILE_BINARY_SVG,    TINT_EXEC    )\
	X(code,        FILE_CODE_SVG,      TINT_EXEC    )\
	X(header,      FILE_HEADER_SVG,    TINT_EXEC    )\
	X(script,      FILE_SCRIPT_SVG,    TINT_EXEC    )\
	X(markup,      FILE_MARKUP_SVG,    TINT_EXEC    )\
	X(data,        FILE_DATA_SVG,      TINT_EXEC    )\
	X(config,      FILE_CONFIG_SVG,    TINT_EXEC    )\
	X(env,         FILE_ENV_SVG,       TINT_EXEC    )\
	X(makefile,    FILE_GEAR_SVG,      TINT_EXEC    )\
	X(patch,       FILE_PATCH_SVG,     TINT_EXEC    )\
	X(vcs,         FILE_VCS_SVG,       TINT_EXEC    )\
	X(archive,     FILE_ARCHIVE_SVG,   TINT_MEDIA   )\
	X(audio,       FILE_AUDIO_SVG,     TINT_MEDIA   )\
	X(image,       FILE_IMAGE_SVG,     TINT_MEDIA   )\
	X(video,       FILE_VIDEO_SVG,     TINT_MEDIA   )\
	X(game,        FILE_GAME_SVG,      TINT_MEDIA   )\
	X(document,    FILE_TEXT_SVG,      TINT_MEDIA   )\
	X(spreadsheet, FILE_SPREADSHEET_SVG,TINT_MEDIA   )\
	X(presentation,FILE_PRESENTATION_SVG,TINT_MEDIA   )\
	X(formula,     FILE_FORMULA_SVG,   TINT_MEDIA   )\
	X(font,        FILE_FONT_SVG,      TINT_MEDIA   )\
	X(mail,        FILE_MAIL_SVG,      TINT_MEDIA   )\
	X(database,    FILE_DATABASE_SVG,  TINT_MEDIA   )\
	X(disk,        FILE_DISK_SVG,      TINT_MEDIA   )\
	X(model,       FILE_MODEL_SVG,     TINT_MEDIA   )\
	X(vector,      FILE_VECTOR_SVG,    TINT_MEDIA   )\
	X(subtitle,    FILE_SUBTITLE_SVG,  TINT_MEDIA   )\
	X(map,         FILE_MAP_SVG,       TINT_MEDIA   )\
	X(torrent,     FILE_TORRENT_SVG,   TINT_MEDIA   )\
	X(calendar,    FILE_CALENDAR_SVG,  TINT_ICON    )\
	X(contact,     FILE_CONTACT_SVG,   TINT_ICON    )\
	X(dna,         FILE_DNA_SVG,       TINT_SCIENCE )\
	X(molecule,    FILE_MOLECULE_SVG,  TINT_SCIENCE )\
	X(atom,        FILE_ATOM_SVG,      TINT_SCIENCE )\
	X(plot,        FILE_PLOT_SVG,      TINT_SCIENCE )\
	X(notebook,    FILE_NOTEBOOK_SVG,  TINT_SCIENCE )\
	X(cluster,     FILE_CLUSTER_SVG,   TINT_EXEC    )\
	X(lock,        FILE_LOCK_SVG,      TINT_ALERT   )\
	X(info,        FILE_INFO_SVG,      TINT_ICON    )\
	X(key,         FILE_KEY_SVG,       TINT_ALERT   )\
	X(checksum,    FILE_CHECKSUM_SVG,  TINT_ALERT   )\
	X(temp,        FILE_TEMP_SVG,      TINT_ALERT   )\
	X(core,        FILE_CORE_SVG,      TINT_ALERT   )\
	X(link_broken, FILE_BROKEN_SVG,    TINT_ALERT   )\
	X(file,        FILE_SVG,           TINT_ICON    )\
	X(up_dir,      UP_DIR_SVG,         TINT_DIR     )\
	X(apps_dir,    FOLDER_APPS_SVG,    TINT_DIR     )\
	X(code_dir,    FOLDER_CODE_SVG,    TINT_DIR     )\
	X(database_dir,FOLDER_DB_SVG,      TINT_DIR     )\
	X(documents_dir,FOLDER_BOOK_SVG,   TINT_DIR     )\
	X(downloads_dir,FOLDER_DOWNLOAD_SVG,TINT_DIR   )\
	X(games_dir,   FOLDER_GAME_SVG,    TINT_DIR     )\
	X(images_dir,  FOLDER_IMAGE_SVG,   TINT_DIR     )\
	X(config_dir,  FOLDER_GEAR_SVG,    TINT_DIR     )\
	X(home_dir,    FOLDER_HOME_SVG,    TINT_DIR     )\
	X(mail_dir,    FOLDER_MAIL_SVG,    TINT_DIR     )\
	X(meme_dir,    FOLDER_MEME_SVG,    TINT_DIR     )\
	X(music_dir,   FOLDER_MUSIC_SVG,   TINT_DIR     )\
	X(science_dir, FOLDER_SCIENCE_SVG, TINT_DIR     )\
	X(videos_dir,  FOLDER_VIDEO_SVG,   TINT_DIR     )\
	X(link_dir,    FOLDER_LINK_SVG,    TINT_DIR     )\
	X(dir,         FOLDER_SVG,         TINT_DIR     )\
	X(trash_dir,   FOLDER_TRASH_SVG,   TINT_ALERT   )\
	X(mount_dir,   FOLDER_MOUNT_SVG,   TINT_ALERT   )


/*
 * The patterns matched against the name of a file, in order of
 * precedence: the first group whose pattern matches decides the icon.
 * The groups of the names one looks at first, such as the leftovers
 * and the secrets, come before the groups of the suffixes that many
 * kinds of file share; and all of them come before the catch-all
 * patterns of the last four lines.
 */
#define PATTERNS_JUNK                                     \
	X("*~",               temp,         MODE_FILE             )\
	X("#*#",              temp,         MODE_FILE             )\
	X("*.bak",            temp,         MODE_FILE             )\
	X("*.orig",           temp,         MODE_FILE             )\
	X("*.tmp",            temp,         MODE_FILE             )\
	X("*.sw[npo]",        temp,         MODE_FILE             )\
	X("*.save",           temp,         MODE_FILE             )\
	X("*.old",            temp,         MODE_FILE             )\
	X("*.part",           temp,         MODE_FILE             )\
	X(".DS_Store",        temp,         MODE_FILE             )\
	X("Thumbs.db",        temp,         MODE_FILE             )\
	X(".directory",       temp,         MODE_FILE             )

/*
 * Locked things: the files that hold a lock, and the files that are
 * kept under one, which open only with a passphrase.
 */
#define PATTERNS_LOCKS                            \
	X("*.lock",           lock,         MODE_FILE             )\
	X("*.lockb",          lock,         MODE_FILE             )\
	X("*.lck",            lock,         MODE_FILE             )\
	X("package-lock.json", lock,         MODE_FILE             )\
	X("*.kdbx",           lock,         MODE_FILE             )\
	X("*.kdb",            lock,         MODE_FILE             )\
	X("*.gpg",            lock,         MODE_FILE             )\
	X("*.age",            lock,         MODE_FILE             )\
	X("*.enc",            lock,         MODE_FILE             )\
	X("*.aes",            lock,         MODE_FILE             )\
	X("*.axx",            lock,         MODE_FILE             )\
	X("*.luks",           lock,         MODE_FILE             )\
	X("*.hc",             lock,         MODE_FILE             )\
	X("*.tc",             lock,         MODE_FILE             )

/*
 * Life, written down: the sequences of genes and proteins, their reads
 * and their alignments, their variants and their annotations.  They come
 * before the archives, for a sequence is most often kept compressed and
 * is a sequence for all that.
 */
#define PATTERNS_SEQUENCES                        \
	X("*.fa",             dna,          MODE_FILE             )\
	X("*.fa.gz",          dna,          MODE_FILE             )\
	X("*.fasta",          dna,          MODE_FILE             )\
	X("*.fasta.gz",       dna,          MODE_FILE             )\
	X("*.fas",            dna,          MODE_FILE             )\
	X("*.fna",            dna,          MODE_FILE             )\
	X("*.fna.gz",         dna,          MODE_FILE             )\
	X("*.ffn",            dna,          MODE_FILE             )\
	X("*.faa",            dna,          MODE_FILE             )\
	X("*.faa.gz",         dna,          MODE_FILE             )\
	X("*.frn",            dna,          MODE_FILE             )\
	X("*.mpfa",           dna,          MODE_FILE             )\
	X("*.seq",            dna,          MODE_FILE             )\
	X("*.fastq",          dna,          MODE_FILE             )\
	X("*.fastq.gz",       dna,          MODE_FILE             )\
	X("*.fq",             dna,          MODE_FILE             )\
	X("*.fq.gz",          dna,          MODE_FILE             )\
	X("*.fastq.bz2",      dna,          MODE_FILE             )\
	X("*.fq.bz2",         dna,          MODE_FILE             )\
	X("*.sam",            dna,          MODE_FILE             )\
	X("*.bam",            dna,          MODE_FILE             )\
	X("*.bai",            dna,          MODE_FILE             )\
	X("*.cram",           dna,          MODE_FILE             )\
	X("*.crai",           dna,          MODE_FILE             )\
	X("*.vcf",            dna,          MODE_FILE             )\
	X("*.vcf.gz",         dna,          MODE_FILE             )\
	X("*.bcf",            dna,          MODE_FILE             )\
	X("*.gvcf",           dna,          MODE_FILE             )\
	X("*.gff",            dna,          MODE_FILE             )\
	X("*.gff3",           dna,          MODE_FILE             )\
	X("*.gff.gz",         dna,          MODE_FILE             )\
	X("*.gtf",            dna,          MODE_FILE             )\
	X("*.gtf.gz",         dna,          MODE_FILE             )\
	X("*.bed",            dna,          MODE_FILE             )\
	X("*.bed.gz",         dna,          MODE_FILE             )\
	X("*.bedgraph",       dna,          MODE_FILE             )\
	X("*.bedpe",          dna,          MODE_FILE             )\
	X("*.bigwig",         dna,          MODE_FILE             )\
	X("*.bw",             dna,          MODE_FILE             )\
	X("*.bigbed",         dna,          MODE_FILE             )\
	X("*.bb",             dna,          MODE_FILE             )\
	X("*.wig",            dna,          MODE_FILE             )\
	X("*.gbk",            dna,          MODE_FILE             )\
	X("*.gbff",           dna,          MODE_FILE             )\
	X("*.genbank",        dna,          MODE_FILE             )\
	X("*.embl",           dna,          MODE_FILE             )\
	X("*.2bit",           dna,          MODE_FILE             )\
	X("*.sra",            dna,          MODE_FILE             )\
	X("*.fast5",          dna,          MODE_FILE             )\
	X("*.pod5",           dna,          MODE_FILE             )\
	X("*.ab1",            dna,          MODE_FILE             )\
	X("*.aln",            dna,          MODE_FILE             )\
	X("*.clustal",        dna,          MODE_FILE             )\
	X("*.msa",            dna,          MODE_FILE             )\
	X("*.sto",            dna,          MODE_FILE             )\
	X("*.stockholm",      dna,          MODE_FILE             )\
	X("*.a3m",            dna,          MODE_FILE             )\
	X("*.hmm",            dna,          MODE_FILE             )\
	X("*.phy",            dna,          MODE_FILE             )\
	X("*.phylip",         dna,          MODE_FILE             )\
	X("*.nex",            dna,          MODE_FILE             )\
	X("*.nexus",          dna,          MODE_FILE             )\
	X("*.nwk",            dna,          MODE_FILE             )\
	X("*.newick",         dna,          MODE_FILE             )\
	X("*.treefile",       dna,          MODE_FILE             )\
	X("*.maf",            dna,          MODE_FILE             )\
	X("*.psl",            dna,          MODE_FILE             )\
	X("*.chain",          dna,          MODE_FILE             )\
	X("*.pileup",         dna,          MODE_FILE             )\
	X("*.mpileup",        dna,          MODE_FILE             )

/*
 * Molecules and crystals: where the atoms are, how they are bonded,
 * and how they move, frame after frame, in a trajectory.
 */
#define PATTERNS_STRUCTURES                       \
	X("*.xyz",            molecule,     MODE_FILE             )\
	X("*.extxyz",         molecule,     MODE_FILE             )\
	X("*.pdb",            molecule,     MODE_FILE             )\
	X("*.pdbqt",          molecule,     MODE_FILE             )\
	X("*.pqr",            molecule,     MODE_FILE             )\
	X("*.ent",            molecule,     MODE_FILE             )\
	X("*.cif",            molecule,     MODE_FILE             )\
	X("*.mmcif",          molecule,     MODE_FILE             )\
	X("*.mcif",           molecule,     MODE_FILE             )\
	X("*.bcif",           molecule,     MODE_FILE             )\
	X("*.mol",            molecule,     MODE_FILE             )\
	X("*.mol2",           molecule,     MODE_FILE             )\
	X("*.sdf",            molecule,     MODE_FILE             )\
	X("*.sd",             molecule,     MODE_FILE             )\
	X("*.smi",            molecule,     MODE_FILE             )\
	X("*.smiles",         molecule,     MODE_FILE             )\
	X("*.inchi",          molecule,     MODE_FILE             )\
	X("*.cml",            molecule,     MODE_FILE             )\
	X("*.mae",            molecule,     MODE_FILE             )\
	X("*.maegz",          molecule,     MODE_FILE             )\
	X("*.xsf",            molecule,     MODE_FILE             )\
	X("*.axsf",           molecule,     MODE_FILE             )\
	X("*.bxsf",           molecule,     MODE_FILE             )\
	X("*.cube",           molecule,     MODE_FILE             )\
	X("*.cub",            molecule,     MODE_FILE             )\
	X("*.gro",            molecule,     MODE_FILE             )\
	X("*.psf",            molecule,     MODE_FILE             )\
	X("*.crd",            molecule,     MODE_FILE             )\
	X("*.cor",            molecule,     MODE_FILE             )\
	X("*.xtl",            molecule,     MODE_FILE             )\
	X("*.res",            molecule,     MODE_FILE             )\
	X("*.vasp",           molecule,     MODE_FILE             )\
	X("*.poscar",         molecule,     MODE_FILE             )\
	X("POSCAR*",          molecule,     MODE_FILE             )\
	X("CONTCAR*",         molecule,     MODE_FILE             )\
	X("XDATCAR*",         molecule,     MODE_FILE             )\
	X("*.cell",           molecule,     MODE_FILE             )\
	X("*.gen",            molecule,     MODE_FILE             )\
	X("*.lmp",            molecule,     MODE_FILE             )\
	X("*.lammps",         molecule,     MODE_FILE             )\
	X("*.lmpdat",         molecule,     MODE_FILE             )\
	X("*.prmtop",         molecule,     MODE_FILE             )\
	X("*.parm7",          molecule,     MODE_FILE             )\
	X("*.rst7",           molecule,     MODE_FILE             )\
	X("*.inpcrd",         molecule,     MODE_FILE             )\
	X("*.mdcrd",          molecule,     MODE_FILE             )\
	X("*.top",            molecule,     MODE_FILE             )\
	X("*.itp",            molecule,     MODE_FILE             )\
	X("*.tpr",            molecule,     MODE_FILE             )\
	X("*.mdp",            molecule,     MODE_FILE             )\
	X("*.xtc",            molecule,     MODE_FILE             )\
	X("*.trr",            molecule,     MODE_FILE             )\
	X("*.dcd",            molecule,     MODE_FILE             )\
	X("*.lammpstrj",      molecule,     MODE_FILE             )\
	X("*.lammpsdump",     molecule,     MODE_FILE             )\
	X("*.traj",           molecule,     MODE_FILE             )\
	X("*.arc",            molecule,     MODE_FILE             )\
	X("*.mol2.gz",        molecule,     MODE_FILE             )\
	X("*.pdb.gz",         molecule,     MODE_FILE             )\
	X("*.cif.gz",         molecule,     MODE_FILE             )\
	X("*.ent.gz",         molecule,     MODE_FILE             )

/*
 * The input and the output of quantum chemistry and of the physics of
 * solids, with the pseudopotentials the electrons are told about.
 */
#define PATTERNS_QUANTUM                          \
	X("*.UPF",            atom,         MODE_FILE             )\
	X("*.upf",            atom,         MODE_FILE             )\
	X("*.psp8",           atom,         MODE_FILE             )\
	X("*.psml",           atom,         MODE_FILE             )\
	X("*.pseudo",         atom,         MODE_FILE             )\
	X("POTCAR*",          atom,         MODE_FILE             )\
	X("INCAR*",           atom,         MODE_FILE             )\
	X("KPOINTS*",         atom,         MODE_FILE             )\
	X("OUTCAR*",          atom,         MODE_FILE             )\
	X("OSZICAR*",         atom,         MODE_FILE             )\
	X("CHGCAR*",          atom,         MODE_FILE             )\
	X("CHG",              atom,         MODE_FILE             )\
	X("WAVECAR*",         atom,         MODE_FILE             )\
	X("DOSCAR*",          atom,         MODE_FILE             )\
	X("EIGENVAL*",        atom,         MODE_FILE             )\
	X("PROCAR*",          atom,         MODE_FILE             )\
	X("LOCPOT*",          atom,         MODE_FILE             )\
	X("ELFCAR*",          atom,         MODE_FILE             )\
	X("vasprun.xml",      atom,         MODE_FILE             )\
	X("*.pwi",            atom,         MODE_FILE             )\
	X("*.pwo",            atom,         MODE_FILE             )\
	X("*.pw.in",          atom,         MODE_FILE             )\
	X("*.pw.out",         atom,         MODE_FILE             )\
	X("*scf.in",          atom,         MODE_FILE             )\
	X("*scf.out",         atom,         MODE_FILE             )\
	X("*nscf.in",         atom,         MODE_FILE             )\
	X("*nscf.out",        atom,         MODE_FILE             )\
	X("*relax.in",        atom,         MODE_FILE             )\
	X("*relax.out",       atom,         MODE_FILE             )\
	X("*.ph.in",          atom,         MODE_FILE             )\
	X("*.ph.out",         atom,         MODE_FILE             )\
	X("*.dos.in",         atom,         MODE_FILE             )\
	X("*.bands.in",       atom,         MODE_FILE             )\
	X("*.projwfc.in",     atom,         MODE_FILE             )\
	X("*.pp.in",          atom,         MODE_FILE             )\
	X("*.win",            atom,         MODE_FILE             )\
	X("*.wout",           atom,         MODE_FILE             )\
	X("*.gjf",            atom,         MODE_FILE             )\
	X("*.gjc",            atom,         MODE_FILE             )\
	X("*.fchk",           atom,         MODE_FILE             )\
	X("*.fch",            atom,         MODE_FILE             )\
	X("*.chk",            atom,         MODE_FILE             )\
	X("*.wfn",            atom,         MODE_FILE             )\
	X("*.wfx",            atom,         MODE_FILE             )\
	X("*.molden",         atom,         MODE_FILE             )\
	X("*.molden.input",   atom,         MODE_FILE             )\
	X("*.fdf",            atom,         MODE_FILE             )\
	X("*.abi",            atom,         MODE_FILE             )\
	X("*.abo",            atom,         MODE_FILE             )\
	X("*.castep",         atom,         MODE_FILE             )\
	X("*.nw",             atom,         MODE_FILE             )\
	X("*.qcin",           atom,         MODE_FILE             )\
	X("*.cp2k",           atom,         MODE_FILE             )\
	X("*.psi4",           atom,         MODE_FILE             )\
	X("*.dal",            atom,         MODE_FILE             )\
	X("*.gbw",            atom,         MODE_FILE             )\
	X("*.cpmd",           atom,         MODE_FILE             )

/*
 * Measurements and results: the arrays, the tables of numbers, the
 * spectra and the volumes one plots, and the scripts that plot them.
 */
#define PATTERNS_SCIDATA                          \
	X("*.dat",            plot,         MODE_FILE             )\
	X("*.xy",             plot,         MODE_FILE             )\
	X("*.xvg",            plot,         MODE_FILE             )\
	X("*.agr",            plot,         MODE_FILE             )\
	X("*.gp",             plot,         MODE_FILE             )\
	X("*.gnu",            plot,         MODE_FILE             )\
	X("*.gnuplot",        plot,         MODE_FILE             )\
	X("*.plt",            plot,         MODE_FILE             )\
	X("*.plot",           plot,         MODE_FILE             )\
	X("*.nc",             plot,         MODE_FILE             )\
	X("*.nc4",            plot,         MODE_FILE             )\
	X("*.netcdf",         plot,         MODE_FILE             )\
	X("*.cdf",            plot,         MODE_FILE             )\
	X("*.grib",           plot,         MODE_FILE             )\
	X("*.grib2",          plot,         MODE_FILE             )\
	X("*.grb",            plot,         MODE_FILE             )\
	X("*.grb2",           plot,         MODE_FILE             )\
	X("*.fits",           plot,         MODE_FILE             )\
	X("*.fit",            plot,         MODE_FILE             )\
	X("*.fts",            plot,         MODE_FILE             )\
	X("*.fz",             plot,         MODE_FILE             )\
	X("*.root",           plot,         MODE_FILE             )\
	X("*.h5",             plot,         MODE_FILE             )\
	X("*.hdf5",           plot,         MODE_FILE             )\
	X("*.hdf",            plot,         MODE_FILE             )\
	X("*.he5",            plot,         MODE_FILE             )\
	X("*.h5ad",           plot,         MODE_FILE             )\
	X("*.loom",           plot,         MODE_FILE             )\
	X("*.nxs",            plot,         MODE_FILE             )\
	X("*.nx5",            plot,         MODE_FILE             )\
	X("*.npy",            plot,         MODE_FILE             )\
	X("*.npz",            plot,         MODE_FILE             )\
	X("*.mat",            plot,         MODE_FILE             )\
	X("*.sav",            plot,         MODE_FILE             )\
	X("*.rds",            plot,         MODE_FILE             )\
	X("*.rdata",          plot,         MODE_FILE             )\
	X("*.rda",            plot,         MODE_FILE             )\
	X("*.feather",        plot,         MODE_FILE             )\
	X("*.vtk",            plot,         MODE_FILE             )\
	X("*.vtu",            plot,         MODE_FILE             )\
	X("*.vtp",            plot,         MODE_FILE             )\
	X("*.vti",            plot,         MODE_FILE             )\
	X("*.vts",            plot,         MODE_FILE             )\
	X("*.vtr",            plot,         MODE_FILE             )\
	X("*.pvd",            plot,         MODE_FILE             )\
	X("*.pvtu",           plot,         MODE_FILE             )\
	X("*.xdmf",           plot,         MODE_FILE             )\
	X("*.xmf",            plot,         MODE_FILE             )\
	X("*.exo",            plot,         MODE_FILE             )\
	X("*.e",              plot,         MODE_FILE             )\
	X("*.mrc",            plot,         MODE_FILE             )\
	X("*.mrcs",           plot,         MODE_FILE             )\
	X("*.ccp4",           plot,         MODE_FILE             )\
	X("*.map.gz",         plot,         MODE_FILE             )\
	X("*.nii",            plot,         MODE_FILE             )\
	X("*.nii.gz",         plot,         MODE_FILE             )\
	X("*.mgz",            plot,         MODE_FILE             )\
	X("*.dcm",            plot,         MODE_FILE             )\
	X("*.edf",            plot,         MODE_FILE             )\
	X("*.spe",            plot,         MODE_FILE             )\
	X("*.jdx",            plot,         MODE_FILE             )\
	X("*.dx",             plot,         MODE_FILE             )\
	X("*.mzml",           plot,         MODE_FILE             )\
	X("*.mzxml",          plot,         MODE_FILE             )\
	X("*.mgf",            plot,         MODE_FILE             )\
	X("*.fid",            plot,         MODE_FILE             )\
	X("*.opju",           plot,         MODE_FILE             )\
	X("*.opj",            plot,         MODE_FILE             )\
	X("*.pzfx",           plot,         MODE_FILE             )\
	X("*.cub.gz",         plot,         MODE_FILE             )\
	X("*.xye",            plot,         MODE_FILE             )\
	X("*.hkl",            plot,         MODE_FILE             )\
	X("*.mtz",            plot,         MODE_FILE             )\
	X("*.sdds",           plot,         MODE_FILE             )\
	X("*.tdms",           plot,         MODE_FILE             )\
	X("*.abf",            plot,         MODE_FILE             )\
	X("*.ibw",            plot,         MODE_FILE             )\
	X("*.pxp",            plot,         MODE_FILE             )

/*
 * Notebooks, where the code, what it printed and what it drew are
 * kept together on the same page.
 */
#define PATTERNS_NOTEBOOKS                        \
	X("*.ipynb",          notebook,     MODE_FILE             )\
	X("*.rmd",            notebook,     MODE_FILE             )\
	X("*.qmd",            notebook,     MODE_FILE             )\
	X("*.nb",             notebook,     MODE_FILE             )\
	X("*.mlx",            notebook,     MODE_FILE             )\
	X("*.sagews",         notebook,     MODE_FILE             )\
	X("*.zpln",           notebook,     MODE_FILE             )\
	X("*.pluto.jl",       notebook,     MODE_FILE             )\
	X("*.dib",            notebook,     MODE_FILE             )\
	X("*.livemd",         notebook,     MODE_FILE             )\
	X("*.jmd",            notebook,     MODE_FILE             )

/*
 * Work sent to a cluster, the workflows that send it, and what the
 * queue writes back.
 */
#define PATTERNS_JOBS                             \
	X("*.slurm",          cluster,      MODE_FILE             )\
	X("*.sbatch",         cluster,      MODE_FILE             )\
	X("*.sub.sh",         cluster,      MODE_FILE             )\
	X("*.pbs",            cluster,      MODE_FILE             )\
	X("*.qsub",           cluster,      MODE_FILE             )\
	X("*.lsf",            cluster,      MODE_FILE             )\
	X("*.sge",            cluster,      MODE_FILE             )\
	X("*.job",            cluster,      MODE_FILE             )\
	X("*.batch",          cluster,      MODE_FILE             )\
	X("slurm-*.out",      cluster,      MODE_FILE             )\
	X("slurm-*.err",      cluster,      MODE_FILE             )\
	X("*.o[0-9]*",        cluster,      MODE_FILE             )\
	X("*.e[0-9]*",        cluster,      MODE_FILE             )\
	X("Snakefile",        cluster,      MODE_FILE             )\
	X("*.smk",            cluster,      MODE_FILE             )\
	X("*.snakefile",      cluster,      MODE_FILE             )\
	X("*.nf",             cluster,      MODE_FILE             )\
	X("nextflow.config",  cluster,      MODE_FILE             )\
	X("*.wdl",            cluster,      MODE_FILE             )\
	X("*.cwl",            cluster,      MODE_FILE             )\
	X("*.ga",             cluster,      MODE_FILE             )\
	X("Makeflow",         cluster,      MODE_FILE             )\
	X("*.condor",         cluster,      MODE_FILE             )\
	X("*.htc",            cluster,      MODE_FILE             )

/*
 * Whole disks, written into a file: the images of optical discs and
 * the disks of virtual machines.
 */
#define PATTERNS_DISKS                            \
	X("*.iso",            disk,         MODE_FILE             )\
	X("*.img",            disk,         MODE_FILE             )\
	X("*.dmg",            disk,         MODE_FILE             )\
	X("*.toast",          disk,         MODE_FILE             )\
	X("*.nrg",            disk,         MODE_FILE             )\
	X("*.mdf",            disk,         MODE_FILE             )\
	X("*.qcow",           disk,         MODE_FILE             )\
	X("*.qcow2",          disk,         MODE_FILE             )\
	X("*.vdi",            disk,         MODE_FILE             )\
	X("*.vmdk",           disk,         MODE_FILE             )\
	X("*.vhd",            disk,         MODE_FILE             )\
	X("*.vhdx",           disk,         MODE_FILE             )\
	X("*.ova",            disk,         MODE_FILE             )\
	X("*.ovf",            disk,         MODE_FILE             )\
	X("*.hdd",            disk,         MODE_FILE             )\
	X("*.hds",            disk,         MODE_FILE             )\
	X("*.squashfs",       disk,         MODE_FILE             )\
	X("*.sfs",            disk,         MODE_FILE             )\
	X("*.wim",            disk,         MODE_FILE             )\
	X("*.raw.xz",         disk,         MODE_FILE             )\
	X("*.img.xz",         disk,         MODE_FILE             )\
	X("*.img.gz",         disk,         MODE_FILE             )

/*
 * Shapes in three dimensions: meshes, scenes, the parts of machines
 * and what a printer is told to lay down.
 */
#define PATTERNS_MODELS                           \
	X("*.stl",            model,        MODE_FILE             )\
	X("*.obj",            model,        MODE_FILE             )\
	X("*.mtl",            model,        MODE_FILE             )\
	X("*.ply",            model,        MODE_FILE             )\
	X("*.off",            model,        MODE_FILE             )\
	X("*.gltf",           model,        MODE_FILE             )\
	X("*.glb",            model,        MODE_FILE             )\
	X("*.fbx",            model,        MODE_FILE             )\
	X("*.dae",            model,        MODE_FILE             )\
	X("*.blend",          model,        MODE_FILE             )\
	X("*.blend1",         model,        MODE_FILE             )\
	X("*.max",            model,        MODE_FILE             )\
	X("*.ma",             model,        MODE_FILE             )\
	X("*.mb",             model,        MODE_FILE             )\
	X("*.c4d",            model,        MODE_FILE             )\
	X("*.usd",            model,        MODE_FILE             )\
	X("*.usda",           model,        MODE_FILE             )\
	X("*.usdc",           model,        MODE_FILE             )\
	X("*.usdz",           model,        MODE_FILE             )\
	X("*.x3d",            model,        MODE_FILE             )\
	X("*.wrl",            model,        MODE_FILE             )\
	X("*.vrml",           model,        MODE_FILE             )\
	X("*.step",           model,        MODE_FILE             )\
	X("*.stp",            model,        MODE_FILE             )\
	X("*.iges",           model,        MODE_FILE             )\
	X("*.igs",            model,        MODE_FILE             )\
	X("*.brep",           model,        MODE_FILE             )\
	X("*.dxf",            model,        MODE_FILE             )\
	X("*.dwg",            model,        MODE_FILE             )\
	X("*.scad",           model,        MODE_FILE             )\
	X("*.3mf",            model,        MODE_FILE             )\
	X("*.amf",            model,        MODE_FILE             )\
	X("*.fcstd",          model,        MODE_FILE             )\
	X("*.f3d",            model,        MODE_FILE             )\
	X("*.sldprt",         model,        MODE_FILE             )\
	X("*.sldasm",         model,        MODE_FILE             )\
	X("*.ipt",            model,        MODE_FILE             )\
	X("*.iam",            model,        MODE_FILE             )\
	X("*.skp",            model,        MODE_FILE             )\
	X("*.gcode",          model,        MODE_FILE             )\
	X("*.bgcode",         model,        MODE_FILE             )\
	X("*.ngc",            model,        MODE_FILE             )\
	X("*.3dm",            model,        MODE_FILE             )\
	X("*.lwo",            model,        MODE_FILE             )\
	X("*.abc",            model,        MODE_FILE             )

/*
 * Drawings made of paths rather than of points, and the diagrams
 * drawn the same way.
 */
#define PATTERNS_VECTORS                          \
	X("*.svg",            vector,       MODE_FILE             )\
	X("*.svgz",           vector,       MODE_FILE             )\
	X("*.ai",             vector,       MODE_FILE             )\
	X("*.eps",            vector,       MODE_FILE             )\
	X("*.cdr",            vector,       MODE_FILE             )\
	X("*.odg",            vector,       MODE_FILE             )\
	X("*.otg",            vector,       MODE_FILE             )\
	X("*.fodg",           vector,       MODE_FILE             )\
	X("*.drawio",         vector,       MODE_FILE             )\
	X("*.dio",            vector,       MODE_FILE             )\
	X("*.dia",            vector,       MODE_FILE             )\
	X("*.emf",            vector,       MODE_FILE             )\
	X("*.wmf",            vector,       MODE_FILE             )\
	X("*.afdesign",       vector,       MODE_FILE             )\
	X("*.sketch",         vector,       MODE_FILE             )\
	X("*.fig",            vector,       MODE_FILE             )\
	X("*.xfig",           vector,       MODE_FILE             )\
	X("*.excalidraw",     vector,       MODE_FILE             )\
	X("*.vsd",            vector,       MODE_FILE             )\
	X("*.vsdx",           vector,       MODE_FILE             )\
	X("*.dot",            vector,       MODE_FILE             )\
	X("*.gv",             vector,       MODE_FILE             )\
	X("*.tikz",           vector,       MODE_FILE             )\
	X("*.ipe",            vector,       MODE_FILE             )\
	X("*.mermaid",        vector,       MODE_FILE             )\
	X("*.mmd",            vector,       MODE_FILE             )\
	X("*.puml",           vector,       MODE_FILE             )\
	X("*.plantuml",       vector,       MODE_FILE             )

/*
 * The words of a film, the days of a calendar, the cards of the
 * people one knows, the places of a map and the seeds of a torrent.
 */
#define PATTERNS_PIM                              \
	X("*.srt",            subtitle,     MODE_FILE             )\
	X("*.sub",            subtitle,     MODE_FILE             )\
	X("*.vtt",            subtitle,     MODE_FILE             )\
	X("*.ass",            subtitle,     MODE_FILE             )\
	X("*.ssa",            subtitle,     MODE_FILE             )\
	X("*.sbv",            subtitle,     MODE_FILE             )\
	X("*.lrc",            subtitle,     MODE_FILE             )\
	X("*.ttml",           subtitle,     MODE_FILE             )\
	X("*.dfxp",           subtitle,     MODE_FILE             )\
	X("*.ics",            calendar,     MODE_FILE             )\
	X("*.ical",           calendar,     MODE_FILE             )\
	X("*.ifb",            calendar,     MODE_FILE             )\
	X("*.vcs",            calendar,     MODE_FILE             )\
	X("*.vcard",          contact,      MODE_FILE             )\
	X("*.ldif",           contact,      MODE_FILE             )\
	X("*.abbu",           contact,      MODE_FILE             )\
	X("*.contact",        contact,      MODE_FILE             )\
	X("*.gpx",            map,          MODE_FILE             )\
	X("*.kml",            map,          MODE_FILE             )\
	X("*.kmz",            map,          MODE_FILE             )\
	X("*.geojson",        map,          MODE_FILE             )\
	X("*.topojson",       map,          MODE_FILE             )\
	X("*.shp",            map,          MODE_FILE             )\
	X("*.shx",            map,          MODE_FILE             )\
	X("*.gpkg",           map,          MODE_FILE             )\
	X("*.osm",            map,          MODE_FILE             )\
	X("*.osm.pbf",        map,          MODE_FILE             )\
	X("*.pbf",            map,          MODE_FILE             )\
	X("*.mbtiles",        map,          MODE_FILE             )\
	X("*.pmtiles",        map,          MODE_FILE             )\
	X("*.tcx",            map,          MODE_FILE             )\
	X("*.igc",            map,          MODE_FILE             )\
	X("*.nmea",           map,          MODE_FILE             )\
	X("*.qgs",            map,          MODE_FILE             )\
	X("*.qgz",            map,          MODE_FILE             )\
	X("*.gml",            map,          MODE_FILE             )\
	X("*.torrent",        torrent,      MODE_FILE             )\
	X("*.magnet",         torrent,      MODE_FILE             )\
	X("*.metalink",       torrent,      MODE_FILE             )\
	X("*.meta4",          torrent,      MODE_FILE             )

/*
 * Secrets and their fingerprints, which are drawn in the colour of
 * the files one looks twice at.
 */
#define PATTERNS_KEYS                                     \
	X("*.core",           core,         MODE_FILE             )\
	X("*.key",            key,          MODE_FILE             )\
	X("*.pem",            key,          MODE_FILE             )\
	X("*.crt",            key,          MODE_FILE             )\
	X("*.cer",            key,          MODE_FILE             )\
	X("*.der",            key,          MODE_FILE             )\
	X("*.p12",            key,          MODE_FILE             )\
	X("*.pfx",            key,          MODE_FILE             )\
	X("*.p7b",            key,          MODE_FILE             )\
	X("*.pub",            key,          MODE_FILE             )\
	X("*.asc",            key,          MODE_FILE             )\
	X("*.crl",            key,          MODE_FILE             )\
	X("*.jks",            key,          MODE_FILE             )\
	X("*.keystore",       key,          MODE_FILE             )\
	X("*.sha*",           checksum,     MODE_FILE             )\
	X("*.md5",            checksum,     MODE_FILE             )\
	X("*.sum",            checksum,     MODE_FILE             )\
	X("*.sig",            checksum,     MODE_FILE             )\
	X("*.signature",      checksum,     MODE_FILE             )\
	X("*.crc",            checksum,     MODE_FILE             )\
	X("id_rsa",           key,          MODE_FILE             )\
	X("id_dsa",           key,          MODE_FILE             )\
	X("id_ecdsa",         key,          MODE_FILE             )\
	X("id_ed25519",       key,          MODE_FILE             )\
	X("id_*_sk",          key,          MODE_FILE             )\
	X("authorized_keys",  key,          MODE_FILE             )\
	X("known_hosts",      key,          MODE_FILE             )\
	X("*.ovpn",           key,          MODE_FILE             )\
	X("*.ppk",            key,          MODE_FILE             )\
	X("*.jwk",            key,          MODE_FILE             )

/*
 * Archives, and the packages the distributions ship in them.
 */
#define PATTERNS_ARCHIVES                                 \
	X("*.tar",            archive,      MODE_FILE             )\
	X("*.taz",            archive,      MODE_FILE             )\
	X("*.tbz2",           archive,      MODE_FILE             )\
	X("*.tgz",            archive,      MODE_FILE             )\
	X("*.txz",            archive,      MODE_FILE             )\
	X("*.zip",            archive,      MODE_FILE             )\
	X("*.gz",             archive,      MODE_FILE             )\
	X("*.bz2",            archive,      MODE_FILE             )\
	X("*.lz4",            archive,      MODE_FILE             )\
	X("*.lzma",           archive,      MODE_FILE             )\
	X("*.lrz",            archive,      MODE_FILE             )\
	X("*.xz",             archive,      MODE_FILE             )\
	X("*.zst",            archive,      MODE_FILE             )\
	X("*.zstd",           archive,      MODE_FILE             )\
	X("*.7z",             archive,      MODE_FILE             )\
	X("*.rar",            archive,      MODE_FILE             )\
	X("*.jar",            archive,      MODE_FILE             )\
	X("*.war",            archive,      MODE_FILE             )\
	X("*.pak",            archive,      MODE_FILE             )\
	X("*.deb",            archive,      MODE_FILE             )\
	X("*.udeb",           archive,      MODE_FILE             )\
	X("*.rpm",            archive,      MODE_FILE             )\
	X("*.apk",            archive,      MODE_FILE             )\
	X("*.pkg",            archive,      MODE_FILE             )\
	X("*.msi",            archive,      MODE_FILE             )\
	X("*.snap",           archive,      MODE_FILE             )\
	X("*.gem",            archive,      MODE_FILE             )\
	X("*.whl",            archive,      MODE_FILE             )\
	X("*.xpi",            archive,      MODE_FILE             )\
	X("*.AppImage",       archive,      MODE_FILE             )\
	X("*.lz",             archive,      MODE_FILE             )\
	X("*.lzo",            archive,      MODE_FILE             )\
	X("*.Z",              archive,      MODE_FILE             )\
	X("*.br",             archive,      MODE_FILE             )\
	X("*.cpio",           archive,      MODE_FILE             )\
	X("*.cab",            archive,      MODE_FILE             )\
	X("*.arj",            archive,      MODE_FILE             )\
	X("*.ace",            archive,      MODE_FILE             )\
	X("*.tbz",            archive,      MODE_FILE             )\
	X("*.tzst",           archive,      MODE_FILE             )\
	X("*.tlz",            archive,      MODE_FILE             )\
	X("*.sit",            archive,      MODE_FILE             )\
	X("*.sitx",           archive,      MODE_FILE             )\
	X("*.alz",            archive,      MODE_FILE             )\
	X("*.egg",            archive,      MODE_FILE             )\
	X("*.nupkg",          archive,      MODE_FILE             )\
	X("*.crx",            archive,      MODE_FILE             )\
	X("*.vsix",           archive,      MODE_FILE             )\
	X("*.zpaq",           archive,      MODE_FILE             )\
	X("*.lha",            archive,      MODE_FILE             )\
	X("*.lzh",            archive,      MODE_FILE             )\
	X("*.shar",           archive,      MODE_FILE             )\
	X("*.ipa",            archive,      MODE_FILE             )\
	X("*.aab",            archive,      MODE_FILE             )\
	X("*.xapk",           archive,      MODE_FILE             )\
	X("*.flatpak",        archive,      MODE_FILE             )

/*
 * Images of game cartridges and discs.
 */
#define PATTERNS_GAMES                                    \
	X("*.nes",            game,         MODE_FILE             )\
	X("*.sfc",            game,         MODE_FILE             )\
	X("*.smc",            game,         MODE_FILE             )\
	X("*.gb",             game,         MODE_FILE             )\
	X("*.gbc",            game,         MODE_FILE             )\
	X("*.sgb",            game,         MODE_FILE             )\
	X("*.gba",            game,         MODE_FILE             )\
	X("*.nds",            game,         MODE_FILE             )\
	X("*.3ds",            game,         MODE_FILE             )\
	X("*.z64",            game,         MODE_FILE             )\
	X("*.n64",            game,         MODE_FILE             )\
	X("*.v64",            game,         MODE_FILE             )\
	X("*.gcm",            game,         MODE_FILE             )\
	X("*.sms",            game,         MODE_FILE             )\
	X("*.pce",            game,         MODE_FILE             )\
	X("*.sgx",            game,         MODE_FILE             )\
	X("*.32x",            game,         MODE_FILE             )\
	X("*.wad",            game,         MODE_FILE             )\
	X("*.chd",            game,         MODE_FILE             )\
	X("*.cue",            game,         MODE_FILE             )\
	X("*.xci",            game,         MODE_FILE             )\
	X("*.nsp",            game,         MODE_FILE             )\
	X("*.cia",            game,         MODE_FILE             )\
	X("*.rom",            game,         MODE_FILE             )

/*
 * Sounds, and the playlists that list them.
 */
#define PATTERNS_SOUNDS                                   \
	X("*.mp[23]",         audio,        MODE_FILE             )\
	X("*.m4a",            audio,        MODE_FILE             )\
	X("*.m4b",            audio,        MODE_FILE             )\
	X("*m3u",             audio,        MODE_FILE             )\
	X("*.ogg",            audio,        MODE_FILE             )\
	X("*.oga",            audio,        MODE_FILE             )\
	X("*.opus",           audio,        MODE_FILE             )\
	X("*.flac",           audio,        MODE_FILE             )\
	X("*.wav",            audio,        MODE_FILE             )\
	X("*.aac",            audio,        MODE_FILE             )\
	X("*.mka",            audio,        MODE_FILE             )\
	X("*.mid*",           audio,        MODE_FILE             )\
	X("*.wv",             audio,        MODE_FILE             )\
	X("*.ape",            audio,        MODE_FILE             )\
	X("*.dsf",            audio,        MODE_FILE             )\
	X("*.tak",            audio,        MODE_FILE             )\
	X("*.spx",            audio,        MODE_FILE             )\
	X("*.aif",            audio,        MODE_FILE             )\
	X("*.aiff",           audio,        MODE_FILE             )\
	X("*.aifc",           audio,        MODE_FILE             )\
	X("*.wma",            audio,        MODE_FILE             )\
	X("*.amr",            audio,        MODE_FILE             )\
	X("*.au",             audio,        MODE_FILE             )\
	X("*.snd",            audio,        MODE_FILE             )\
	X("*.caf",            audio,        MODE_FILE             )\
	X("*.alac",           audio,        MODE_FILE             )\
	X("*.mod",            audio,        MODE_FILE             )\
	X("*.xm",             audio,        MODE_FILE             )\
	X("*.s3m",            audio,        MODE_FILE             )\
	X("*.it",             audio,        MODE_FILE             )\
	X("*.mpc",            audio,        MODE_FILE             )\
	X("*.ra",             audio,        MODE_FILE             )\
	X("*.voc",            audio,        MODE_FILE             )

/*
 * Moving pictures.
 */
#define PATTERNS_VIDEOS                                   \
	X("*.mp4",            video,        MODE_FILE             )\
	X("*.m4v",            video,        MODE_FILE             )\
	X("*.webm",           video,        MODE_FILE             )\
	X("*.mkv",            video,        MODE_FILE             )\
	X("*.mov",            video,        MODE_FILE             )\
	X("*.ogv",            video,        MODE_FILE             )\
	X("*.avi",            video,        MODE_FILE             )\
	X("*.wmv",            video,        MODE_FILE             )\
	X("*.mp[ge]",         video,        MODE_FILE             )\
	X("*.3gp",            video,        MODE_FILE             )\
	X("*.flv",            video,        MODE_FILE             )\
	X("*.f4v",            video,        MODE_FILE             )\
	X("*.vob",            video,        MODE_FILE             )\
	X("*.rm*",            video,        MODE_FILE             )\
	X("*.asf",            video,        MODE_FILE             )\
	X("*.m2ts",           video,        MODE_FILE             )\
	X("*.mts",            video,        MODE_FILE             )\
	X("*.m2v",            video,        MODE_FILE             )\
	X("*.ogm",            video,        MODE_FILE             )\
	X("*.divx",           video,        MODE_FILE             )\
	X("*.y4m",            video,        MODE_FILE             )\
	X("*.mxf",            video,        MODE_FILE             )\
	X("*.dv",             video,        MODE_FILE             )\
	X("*.hevc",           video,        MODE_FILE             )\
	X("*.h264",           video,        MODE_FILE             )\
	X("*.h265",           video,        MODE_FILE             )

/*
 * Still pictures, both the ones one publishes and the ones one
 * keeps drawing.
 */
#define PATTERNS_IMAGES                                   \
	X("*.xbm",            image,        MODE_FILE             )\
	X("*.xpm",            image,        MODE_FILE             )\
	X("*.p[bgp]m",        image,        MODE_FILE             )\
	X("*.png",            image,        MODE_FILE             )\
	X("*.bmp",            image,        MODE_FILE             )\
	X("*.gif",            image,        MODE_FILE             )\
	X("*.tif*",           image,        MODE_FILE             )\
	X("*.jpeg",           image,        MODE_FILE             )\
	X("*.jpg",            image,        MODE_FILE             )\
	X("*.jpe",            image,        MODE_FILE             )\
	X("*.webp",           image,        MODE_FILE             )\
	X("*.avif",           image,        MODE_FILE             )\
	X("*.hei[cf]",        image,        MODE_FILE             )\
	X("*.jxl",            image,        MODE_FILE             )\
	X("*.qoi",            image,        MODE_FILE             )\
	X("*.tga",            image,        MODE_FILE             )\
	X("*.ico*",           image,        MODE_FILE             )\
	X("*.xwd",            image,        MODE_FILE             )\
	X("*.psd",            image,        MODE_FILE             )\
	X("*.xcf",            image,        MODE_FILE             )\
	X("*.kra",            image,        MODE_FILE             )\
	X("*.ora",            image,        MODE_FILE             )\
	X("*.cr2",            image,        MODE_FILE             )\
	X("*.cr3",            image,        MODE_FILE             )\
	X("*.crw",            image,        MODE_FILE             )\
	X("*.nef",            image,        MODE_FILE             )\
	X("*.nrw",            image,        MODE_FILE             )\
	X("*.arw",            image,        MODE_FILE             )\
	X("*.srf",            image,        MODE_FILE             )\
	X("*.sr2",            image,        MODE_FILE             )\
	X("*.dng",            image,        MODE_FILE             )\
	X("*.orf",            image,        MODE_FILE             )\
	X("*.rw2",            image,        MODE_FILE             )\
	X("*.raf",            image,        MODE_FILE             )\
	X("*.pef",            image,        MODE_FILE             )\
	X("*.srw",            image,        MODE_FILE             )\
	X("*.x3f",            image,        MODE_FILE             )\
	X("*.3fr",            image,        MODE_FILE             )\
	X("*.erf",            image,        MODE_FILE             )\
	X("*.kdc",            image,        MODE_FILE             )\
	X("*.mrw",            image,        MODE_FILE             )\
	X("*.exr",            image,        MODE_FILE             )\
	X("*.hdr",            image,        MODE_FILE             )\
	X("*.jp2",            image,        MODE_FILE             )\
	X("*.j2k",            image,        MODE_FILE             )\
	X("*.jpx",            image,        MODE_FILE             )\
	X("*.jfif",           image,        MODE_FILE             )\
	X("*.apng",           image,        MODE_FILE             )\
	X("*.mng",            image,        MODE_FILE             )\
	X("*.dds",            image,        MODE_FILE             )\
	X("*.pcx",            image,        MODE_FILE             )\
	X("*.pnm",            image,        MODE_FILE             )\
	X("*.pam",            image,        MODE_FILE             )\
	X("*.icns",           image,        MODE_FILE             )\
	X("*.cur",            image,        MODE_FILE             )\
	X("*.ani",            image,        MODE_FILE             )\
	X("*.pdn",            image,        MODE_FILE             )\
	X("*.clip",           image,        MODE_FILE             )\
	X("*.procreate",      image,        MODE_FILE             )\
	X("*.afphoto",        image,        MODE_FILE             )\
	X("*.cbz",            image,        MODE_FILE             )\
	X("*.cbr",            image,        MODE_FILE             )

/*
 * Fonts.
 */
#define PATTERNS_FONTS                                    \
	X("*.tt[fc]",         font,         MODE_FILE             )\
	X("*.otf",            font,         MODE_FILE             )\
	X("*.otc",            font,         MODE_FILE             )\
	X("*.woff2",          font,         MODE_FILE             )\
	X("*.woff",           font,         MODE_FILE             )\
	X("*.pfb",            font,         MODE_FILE             )\
	X("*.pfa",            font,         MODE_FILE             )\
	X("*.pcf",            font,         MODE_FILE             )\
	X("*.bdf",            font,         MODE_FILE             )\
	X("*.fon",            font,         MODE_FILE             )\
	X("*.fnt",            font,         MODE_FILE             )\
	X("*.dfont",          font,         MODE_FILE             )

/*
 * Messages, as they are kept in mailboxes.
 */
#define PATTERNS_MAILS                                    \
	X("*.eml",            mail,         MODE_FILE             )\
	X("*.emlx",           mail,         MODE_FILE             )\
	X("*.mbox",           mail,         MODE_FILE             )\
	X("*.mbx",            mail,         MODE_FILE             )\
	X("*.msg",            mail,         MODE_FILE             )\
	X("*.emml",           mail,         MODE_FILE             )\
	X("*.msf",            mail,         MODE_FILE             )

/*
 * Databases and the queries that fill them.
 */
#define PATTERNS_DATABASES                                \
	X("*.db",             database,     MODE_FILE             )\
	X("*.db3",            database,     MODE_FILE             )\
	X("*.fdb",            database,     MODE_FILE             )\
	X("*.dbf",            database,     MODE_FILE             )\
	X("*.sqlite",         database,     MODE_FILE             )\
	X("*.sqlite3",        database,     MODE_FILE             )\
	X("*.sql",            database,     MODE_FILE             )\
	X("*.mdb",            database,     MODE_FILE             )\
	X("*.accdb",          database,     MODE_FILE             )

/*
 * The files that are in a directory only to be read. They come
 * before the sources, for a file called README.md is read rather
 * than compiled, whatever its suffix says.
 */
#define PATTERNS_READMES                                  \
	X("*.[1-9]",          info,         MODE_FILE             )\
	X("README*",          info,         MODE_FILE             )\
	X("COPYING*",         info,         MODE_FILE             )\
	X("LICENSE*",         info,         MODE_FILE             )\
	X("LICENCE*",         info,         MODE_FILE             )\
	X("COPYRIGHT*",       info,         MODE_FILE             )\
	X("CHANGELOG*",       info,         MODE_FILE             )\
	X("CHANGES*",         info,         MODE_FILE             )\
	X("AUTHORS*",         info,         MODE_FILE             )\
	X("CONTRIBUTORS*",    info,         MODE_FILE             )\
	X("CONTRIBUTING*",    info,         MODE_FILE             )\
	X("NOTICE*",          info,         MODE_FILE             )\
	X("INSTALL*",         info,         MODE_FILE             )\
	X("NEWS*",            info,         MODE_FILE             )\
	X("TODO*",            info,         MODE_FILE             )\
	X("HISTORY*",         info,         MODE_FILE             )\
	X("SECURITY*",        info,         MODE_FILE             )\
	X("CODE_OF_CONDUCT*", info,         MODE_FILE             )\
	X("*.nfo",            info,         MODE_FILE             )

/*
 * Spreadsheets, presentations, and the sources of typeset
 * documents.
 */
#define PATTERNS_OFFICE                                   \
	X("*.tex",            formula,      MODE_FILE             )\
	X("*.latex",          formula,      MODE_FILE             )\
	X("*.ltx",            formula,      MODE_FILE             )\
	X("*.bib",            formula,      MODE_FILE             )\
	X("*.bbl",            formula,      MODE_FILE             )\
	X("*.cls",            formula,      MODE_FILE             )\
	X("*.sty",            formula,      MODE_FILE             )\
	X("*.dtx",            formula,      MODE_FILE             )\
	X("*.texi",           formula,      MODE_FILE             )\
	X("*.texinfo",        formula,      MODE_FILE             )\
	X("*.csv",            spreadsheet,  MODE_FILE             )\
	X("*.tsv",            spreadsheet,  MODE_FILE             )\
	X("*.xls*",           spreadsheet,  MODE_FILE             )\
	X("*.ods",            spreadsheet,  MODE_FILE             )\
	X("*.xlt",            spreadsheet,  MODE_FILE             )\
	X("*.numbers",        spreadsheet,  MODE_FILE             )\
	X("*.ppt*",           presentation, MODE_FILE             )\
	X("*.odp",            presentation, MODE_FILE             )

/*
 * What one builds a program with: makefiles, build definitions,
 * and the patches and version-control files that go with them.
 */
#define PATTERNS_BUILDS                                   \
	X("*akefile",         makefile,     MODE_FILE             )\
	X("*akefile.*",       makefile,     MODE_FILE             )\
	X("*.mk",             makefile,     MODE_FILE             )\
	X("*.mak",            makefile,     MODE_FILE             )\
	X("*.am",             makefile,     MODE_FILE             )\
	X("*.m4",             makefile,     MODE_FILE             )\
	X("*.cmake",          makefile,     MODE_FILE             )\
	X("CMakeLists.txt",   makefile,     MODE_FILE             )\
	X("CMakeCache.txt",   makefile,     MODE_FILE             )\
	X("*.ninja",          makefile,     MODE_FILE             )\
	X("*.bazel",          makefile,     MODE_FILE             )\
	X("*.bzl",            makefile,     MODE_FILE             )\
	X("meson.build",      makefile,     MODE_FILE             )\
	X("Kconfig*",         makefile,     MODE_FILE             )\
	X("Justfile",         makefile,     MODE_FILE             )\
	X("Gemfile*",         makefile,     MODE_FILE             )\
	X("*.gemspec",        makefile,     MODE_FILE             )\
	X("*.cabal",          makefile,     MODE_FILE             )\
	X("Dockerfile*",      makefile,     MODE_FILE             )\
	X("Containerfile*",   makefile,     MODE_FILE             )\
	X("PKGBUILD",         makefile,     MODE_FILE             )\
	X("configure",        makefile,     MODE_FILE             )\
	X("configure.ac",     makefile,     MODE_FILE             )\
	X("configure.in",     makefile,     MODE_FILE             )\
	X("*.patch",          patch,        MODE_FILE             )\
	X("*.diff",           patch,        MODE_FILE             )\
	X("*.rej",            patch,        MODE_FILE             )\
	X(".gitignore",       vcs,          MODE_FILE             )\
	X(".gitattributes",   vcs,          MODE_FILE             )\
	X(".gitmodules",      vcs,          MODE_FILE             )\
	X(".gitconfig",       vcs,          MODE_FILE             )\
	X(".gitkeep",         vcs,          MODE_FILE             )\
	X(".gitlab-ci.y*ml",  vcs,          MODE_FILE             )\
	X(".hgignore",        vcs,          MODE_FILE             )\
	X(".bzrignore",       vcs,          MODE_FILE             )\
	X(".svnignore",       vcs,          MODE_FILE             )\
	X(".cvsignore",       vcs,          MODE_FILE             )\
	X(".travis.y*ml",     vcs,          MODE_FILE             )\
	X("Jenkinsfile",      vcs,          MODE_FILE             )\
	X("*.ebuild",         makefile,     MODE_FILE             )\
	X("*.eclass",         makefile,     MODE_FILE             )\
	X("metadata.xml",     makefile,     MODE_FILE             )\
	X("Manifest",         makefile,     MODE_FILE             )\
	X("make.conf",        makefile,     MODE_FILE             )\
	X("*.spec",           makefile,     MODE_FILE             )\
	X("SConstruct",       makefile,     MODE_FILE             )\
	X("SConscript",       makefile,     MODE_FILE             )\
	X("*.gradle",         makefile,     MODE_FILE             )\
	X("*.gradle.kts",     makefile,     MODE_FILE             )\
	X("pom.xml",          makefile,     MODE_FILE             )\
	X("build.xml",        makefile,     MODE_FILE             )\
	X("pyproject.toml",   makefile,     MODE_FILE             )\
	X("setup.py",         makefile,     MODE_FILE             )\
	X("setup.cfg",        makefile,     MODE_FILE             )\
	X("requirements*.txt", makefile,     MODE_FILE             )\
	X("Pipfile",          makefile,     MODE_FILE             )\
	X("Cargo.toml",       makefile,     MODE_FILE             )\
	X("go.mod",           makefile,     MODE_FILE             )\
	X("*.nimble",         makefile,     MODE_FILE             )\
	X("package.json",     makefile,     MODE_FILE             )\
	X("composer.json",    makefile,     MODE_FILE             )\
	X("Vagrantfile",      makefile,     MODE_FILE             )\
	X("Procfile",         makefile,     MODE_FILE             )\
	X("*.dockerfile",     makefile,     MODE_FILE             )\
	X("flake.nix",        makefile,     MODE_FILE             )\
	X("default.nix",      makefile,     MODE_FILE             )\
	X("shell.nix",        makefile,     MODE_FILE             )\
	X("*.nix",            makefile,     MODE_FILE             )

/*
 * Sources. The suffixes of the headers and of the compiled sources
 * come first, for they are the ones the user types the most.
 */
#define PATTERNS_SOURCES                                  \
	X("*.h",              header,       MODE_FILE             )\
	X("*.hpp",            header,       MODE_FILE             )\
	X("*.hxx",            header,       MODE_FILE             )\
	X("*.hh",             header,       MODE_FILE             )\
	X("*.h++",            header,       MODE_FILE             )\
	X("*.inl",            header,       MODE_FILE             )\
	X("*.ipp",            header,       MODE_FILE             )\
	X("*.tcc",            header,       MODE_FILE             )\
	X("*.cuh",            header,       MODE_FILE             )\
	X("*.inc",            header,       MODE_FILE             )\
	X("*.def",            header,       MODE_FILE             )\
	X("*.c",              code,         MODE_FILE             )\
	X("*.cpp",            code,         MODE_FILE             )\
	X("*.cxx",            code,         MODE_FILE             )\
	X("*.c++",            code,         MODE_FILE             )\
	X("*.cc",             code,         MODE_FILE             )\
	X("*.m",              code,         MODE_FILE             )\
	X("*.mm",             code,         MODE_FILE             )\
	X("*.f",              code,         MODE_FILE             )\
	X("*.f[0-9][0-9]",    code,         MODE_FILE             )\
	X("*.for",            code,         MODE_FILE             )\
	X("*.adb",            code,         MODE_FILE             )\
	X("*.ads",            code,         MODE_FILE             )\
	X("*.pas",            code,         MODE_FILE             )\
	X("*.pp",             code,         MODE_FILE             )\
	X("*.java",           code,         MODE_FILE             )\
	X("*.kt*",            code,         MODE_FILE             )\
	X("*.scala",          code,         MODE_FILE             )\
	X("*.groovy",         code,         MODE_FILE             )\
	X("*.go",             code,         MODE_FILE             )\
	X("*.rs",             code,         MODE_FILE             )\
	X("*.swift",          code,         MODE_FILE             )\
	X("*.cs",             code,         MODE_FILE             )\
	X("*.fs",             code,         MODE_FILE             )\
	X("*.d",              code,         MODE_FILE             )\
	X("*.zig",            code,         MODE_FILE             )\
	X("*.nim",            code,         MODE_FILE             )\
	X("*.cr",             code,         MODE_FILE             )\
	X("*.vala",           code,         MODE_FILE             )\
	X("*.hs",             code,         MODE_FILE             )\
	X("*.erl",            code,         MODE_FILE             )\
	X("*.hrl",            code,         MODE_FILE             )\
	X("*.ex",             code,         MODE_FILE             )\
	X("*.exs",            code,         MODE_FILE             )\
	X("*.clj*",           code,         MODE_FILE             )\
	X("*.scm",            code,         MODE_FILE             )\
	X("*.rkt",            code,         MODE_FILE             )\
	X("*.lisp",           code,         MODE_FILE             )\
	X("*.cl",             code,         MODE_FILE             )\
	X("*.s",              code,         MODE_FILE             )\
	X("*.asm",            code,         MODE_FILE             )\
	X("*.pyx",            code,         MODE_FILE             )\
	X("*.ts",             code,         MODE_FILE             )\
	X("*.tsx",            code,         MODE_FILE             )\
	X("*.jsx",            code,         MODE_FILE             )\
	X("*.vhd*",           code,         MODE_FILE             )\
	X("*.sol",            code,         MODE_FILE             )\
	X("*.jl",             code,         MODE_FILE             )\
	X("*.r",              code,         MODE_FILE             )\
	X("*.glsl",           code,         MODE_FILE             )\
	X("*.vert",           code,         MODE_FILE             )\
	X("*.frag",           code,         MODE_FILE             )\
	X("*.hlsl",           code,         MODE_FILE             )\
	X("*.cu",             code,         MODE_FILE             )\
	X("*.dart",           code,         MODE_FILE             )\
	X("*.ml",             code,         MODE_FILE             )\
	X("*.mli",            code,         MODE_FILE             )\
	X("*.fsi",            code,         MODE_FILE             )\
	X("*.fsx",            code,         MODE_FILE             )\
	X("*.v",              code,         MODE_FILE             )\
	X("*.sv",             code,         MODE_FILE             )\
	X("*.svh",            code,         MODE_FILE             )\
	X("*.ll",             code,         MODE_FILE             )\
	X("*.mlir",           code,         MODE_FILE             )\
	X("*.wgsl",           code,         MODE_FILE             )\
	X("*.metal",          code,         MODE_FILE             )\
	X("*.pyi",            code,         MODE_FILE             )\
	X("*.elm",            code,         MODE_FILE             )\
	X("*.purs",           code,         MODE_FILE             )\
	X("*.idr",            code,         MODE_FILE             )\
	X("*.agda",           code,         MODE_FILE             )\
	X("*.lean",           code,         MODE_FILE             )\
	X("*.hx",             code,         MODE_FILE             )\
	X("*.odin",           code,         MODE_FILE             )\
	X("*.gleam",          code,         MODE_FILE             )\
	X("*.mojo",           code,         MODE_FILE             )\
	X("*.cbl",            code,         MODE_FILE             )\
	X("*.cob",            code,         MODE_FILE             )\
	X("*.ino",            code,         MODE_FILE             )\
	X("*.pde",            code,         MODE_FILE             )\
	X("*.qml",            code,         MODE_FILE             )\
	X("*.sas",            code,         MODE_FILE             )\
	X("*.do",             code,         MODE_FILE             )\
	X("*.ado",            code,         MODE_FILE             )\
	X("*.sps",            code,         MODE_FILE             )\
	X("*.stan",           code,         MODE_FILE             )\
	X("*.tf",             code,         MODE_FILE             )\
	X("*.tfvars",         code,         MODE_FILE             )\
	X("*.graphql",        code,         MODE_FILE             )\
	X("*.gql",            code,         MODE_FILE             )

/*
 * Scripts, that is, sources that are run rather than compiled.
 */
#define PATTERNS_SCRIPTS                                  \
	X("*.sh",             script,       MODE_FILE             )\
	X("*.bash",           script,       MODE_FILE             )\
	X("*.ash",            script,       MODE_FILE             )\
	X("*.zsh",            script,       MODE_FILE             )\
	X("*.ksh",            script,       MODE_FILE             )\
	X("*.csh",            script,       MODE_FILE             )\
	X("*.tcsh",           script,       MODE_FILE             )\
	X("*.fish",           script,       MODE_FILE             )\
	X("*.awk",            script,       MODE_FILE             )\
	X("*.py",             script,       MODE_FILE             )\
	X("*.pl",             script,       MODE_FILE             )\
	X("*.pm",             script,       MODE_FILE             )\
	X("*.rb",             script,       MODE_FILE             )\
	X("*.lua",            script,       MODE_FILE             )\
	X("*.tcl",            script,       MODE_FILE             )\
	X("*.php",            script,       MODE_FILE             )\
	X("*.js",             script,       MODE_FILE             )\
	X("*.mjs",            script,       MODE_FILE             )\
	X("*.cjs",            script,       MODE_FILE             )\
	X("*.el",             script,       MODE_FILE             )\
	X("*.vim",            script,       MODE_FILE             )\
	X("*.ps1",            script,       MODE_FILE             )\
	X("*.psm1",           script,       MODE_FILE             )\
	X("*.bat",            script,       MODE_FILE             )\
	X("*.cmd",            script,       MODE_FILE             )\
	X("*.applescript",    script,       MODE_FILE             )\
	X("*.nu",             script,       MODE_FILE             )\
	X("*.raku",           script,       MODE_FILE             )\
	X("*.p6",             script,       MODE_FILE             )\
	X("*.xonsh",          script,       MODE_FILE             )\
	X("*.nf.sh",          script,       MODE_FILE             )

/*
 * Markup: what is written for another program to lay out.
 */
#define PATTERNS_MARKUP                                   \
	X("*.htm*",           markup,       MODE_FILE             )\
	X("*.xml",            markup,       MODE_FILE             )\
	X("*.xsl*",           markup,       MODE_FILE             )\
	X("*.xsd",            markup,       MODE_FILE             )\
	X("*.dtd",            markup,       MODE_FILE             )\
	X("*.css",            markup,       MODE_FILE             )\
	X("*.scss",           markup,       MODE_FILE             )\
	X("*.less",           markup,       MODE_FILE             )\
	X("*.sass",           markup,       MODE_FILE             )\
	X("*.sgml",           markup,       MODE_FILE             )\
	X("*.rss",            markup,       MODE_FILE             )\
	X("*.atom",           markup,       MODE_FILE             )\
	X("*.ui",             markup,       MODE_FILE             )\
	X("*.qrc",            markup,       MODE_FILE             )\
	X("*.vue",            markup,       MODE_FILE             )

/*
 * Structured data, which is read by programs rather than by
 * people.
 */
#define PATTERNS_DATA                                     \
	X("*.json",           data,         MODE_FILE             )\
	X("*.json[5c]",       data,         MODE_FILE             )\
	X("*.jsonl",          data,         MODE_FILE             )\
	X("*.ndjson",         data,         MODE_FILE             )\
	X("*.yaml",           data,         MODE_FILE             )\
	X("*.yml",            data,         MODE_FILE             )\
	X("*.toml",           data,         MODE_FILE             )\
	X("*.edn",            data,         MODE_FILE             )\
	X("*.plist",          data,         MODE_FILE             )\
	X("*.proto",          data,         MODE_FILE             )\
	X("*.po",             data,         MODE_FILE             )\
	X("*.pot",            data,         MODE_FILE             )\
	X("*.parquet",        data,         MODE_FILE             )\
	X("*.arrow",          data,         MODE_FILE             )\
	X("*.pkl",            data,         MODE_FILE             )\
	X("*.pickle",         data,         MODE_FILE             )\
	X("*.onnx",           data,         MODE_FILE             )

/*
 * Configuration, both the files ending in a suffix and the
 * dotfiles of the well-known programs.
 */
#define PATTERNS_CONFIGS                                  \
	X(".env*",            env,          MODE_FILE             )\
	X("*.env.*",          env,          MODE_FILE             )\
	X("*.env",            env,          MODE_FILE             )\
	X("env",              env,          MODE_FILE             )\
	X("*.conf",           config,       MODE_FILE             )\
	X("*.cfg",            config,       MODE_FILE             )\
	X("*.ini",            config,       MODE_FILE             )\
	X("*.rc",             config,       MODE_FILE             )\
	X("*.properties",     config,       MODE_FILE             )\
	X("*.prefs",          config,       MODE_FILE             )\
	X("*.service",        config,       MODE_FILE             )\
	X("*.socket",         config,       MODE_FILE             )\
	X("*.timer",          config,       MODE_FILE             )\
	X("*.mount",          config,       MODE_FILE             )\
	X("*.policy",         config,       MODE_FILE             )\
	X("*.config",         config,       MODE_FILE             )\
	X("*.editorconfig",   config,       MODE_FILE             )\
	X("Xresources",       config,       MODE_FILE             )\
	X(".Xresources",      config,       MODE_FILE             )\
	X("Xdefaults",        config,       MODE_FILE             )\
	X(".Xdefaults",       config,       MODE_FILE             )\
	X(".Xmodmap",         config,       MODE_FILE             )\
	X(".Xcompose",        config,       MODE_FILE             )\
	X(".xinitrc",         config,       MODE_FILE             )\
	X(".xsession",        config,       MODE_FILE             )\
	X(".inputrc",         config,       MODE_FILE             )\
	X(".vimrc",           config,       MODE_FILE             )\
	X(".gvimrc",          config,       MODE_FILE             )\
	X(".emacs",           config,       MODE_FILE             )\
	X(".bashrc",          config,       MODE_FILE             )\
	X(".bash_profile",    config,       MODE_FILE             )\
	X(".zshrc",           config,       MODE_FILE             )\
	X(".profile",         config,       MODE_FILE             )\
	X(".cshrc",           config,       MODE_FILE             )\
	X(".tmux.conf",       config,       MODE_FILE             )\
	X(".screenrc",        config,       MODE_FILE             )\
	X(".netrc",           config,       MODE_FILE             )\
	X(".curlrc",          config,       MODE_FILE             )\
	X("config",           config,       MODE_FILE             )

/*
 * Binaries: the ones that run, and the ones that only hold data a
 * program reads.
 */
#define PATTERNS_BINARIES                                 \
	X("*.bin",            binary,       MODE_FILE             )\
	X("*.exe",            binary,       MODE_FILE             )\
	X("*.dll",            binary,       MODE_FILE             )\
	X("*.ko",             binary,       MODE_FILE             )\
	X("*.sys",            binary,       MODE_FILE             )\
	X("*.efi",            binary,       MODE_FILE             )\
	X("*.wasm",           binary,       MODE_FILE             )\
	X("*.class",          binary,       MODE_FILE             )\
	X("*.py[co]",         binary,       MODE_FILE             )\
	X("*.pyd",            binary,       MODE_FILE             )\
	X("*.mo",             binary,       MODE_FILE             )\
	X("*.gmo",            binary,       MODE_FILE             )\
	X("*.la",             binary,       MODE_FILE             )\
	X("*.lo",             binary,       MODE_FILE             )\
	X("*.lib",            binary,       MODE_FILE             )\
	X("*.elf",            binary,       MODE_FILE             )\
	X("*.o",              object,       MODE_FILE             )\
	X("*.so",             object,       MODE_FILE             )\
	X("*.a",              object,       MODE_FILE             )\
	X("vmlinuz*",         binary,       MODE_FILE             )\
	X("vmlinux*",         binary,       MODE_FILE             )\
	X("initramfs*",       binary,       MODE_FILE             )\
	X("initrd*",          binary,       MODE_FILE             )\
	X("bzImage",          binary,       MODE_FILE             )\
	X("*.spv",            binary,       MODE_FILE             )\
	X("*.bc",             binary,       MODE_FILE             )\
	X("*.dylib",          binary,       MODE_FILE             )\
	X("core",             core,         MODE_FILE             )\
	X("core.[0-9]*",      core,         MODE_FILE             )

/*
 * Documents, which are read for what they say.
 */
#define PATTERNS_DOCS                                     \
	X("*.pdf",            document,     MODE_FILE             )\
	X("*.epub",           document,     MODE_FILE             )\
	X("*.mobi",           document,     MODE_FILE             )\
	X("*.azw?",           document,     MODE_FILE             )\
	X("*.djvu",           document,     MODE_FILE             )\
	X("*.ps",             document,     MODE_FILE             )\
	X("*.xps",            document,     MODE_FILE             )\
	X("*.chm",            document,     MODE_FILE             )\
	X("*.txt",            document,     MODE_FILE             )\
	X("*.text",           document,     MODE_FILE             )\
	X("*.md",             document,     MODE_FILE             )\
	X("*.markdown",       document,     MODE_FILE             )\
	X("*.rst",            document,     MODE_FILE             )\
	X("*.adoc",           document,     MODE_FILE             )\
	X("*.asciidoc",       document,     MODE_FILE             )\
	X("*.org",            document,     MODE_FILE             )\
	X("*.rtf",            document,     MODE_FILE             )\
	X("*.log",            document,     MODE_FILE             )\
	X("*.doc",            document,     MODE_FILE             )\
	X("*.doc[xm]",        document,     MODE_FILE             )\
	X("*.odt",            document,     MODE_FILE             )\
	X("*.pages",          document,     MODE_FILE             )\
	X("*.abw",            document,     MODE_FILE             )\
	X("*.desktop",        executable,   MODE_FILE             )\
	X("*.out",            document,     MODE_FILE             )\
	X("*.err",            document,     MODE_FILE             )\
	X("*.fb2",            document,     MODE_FILE             )\
	X("*.lit",            document,     MODE_FILE             )\
	X("*.wpd",            document,     MODE_FILE             )\
	X("*.wps",            document,     MODE_FILE             )\
	X("*.hwp",            document,     MODE_FILE             )\
	X("*.one",            document,     MODE_FILE             )

/*
 * Patterns matched against the name of a file, in order of precedence:
 * the first group whose pattern matches decides the icon.  The groups of
 * the names one looks at first (the leftovers, the secrets, the sources)
 * come before the groups of the names that are common to many kinds of
 * file; and everything comes before the catch-all patterns of the last
 * four lines.
 */
#define PATTERNS                                          \
	X("..",               up_dir,       MODE_DIR              )\
	X("*.so.[0-9]*",      object,       MODE_FILE             )\
	PATTERNS_JUNK \
	PATTERNS_KEYS \
	PATTERNS_LOCKS \
	PATTERNS_SEQUENCES \
	PATTERNS_STRUCTURES \
	PATTERNS_QUANTUM \
	PATTERNS_SCIDATA \
	PATTERNS_NOTEBOOKS \
	PATTERNS_JOBS \
	PATTERNS_DISKS \
	PATTERNS_MODELS \
	PATTERNS_VECTORS \
	PATTERNS_PIM \
	PATTERNS_ARCHIVES \
	PATTERNS_GAMES \
	PATTERNS_SOUNDS \
	PATTERNS_VIDEOS \
	PATTERNS_IMAGES \
	PATTERNS_FONTS \
	PATTERNS_MAILS \
	PATTERNS_DATABASES \
	PATTERNS_READMES \
	PATTERNS_OFFICE \
	PATTERNS_BUILDS \
	PATTERNS_SOURCES \
	PATTERNS_SCRIPTS \
	PATTERNS_MARKUP \
	PATTERNS_DATA \
	PATTERNS_CONFIGS \
	PATTERNS_BINARIES \
	PATTERNS_DOCS \
	X("*",                executable,   MODE_FILE|MODE_EXEC   )\
	X("*",                link_dir,     MODE_DIR|MODE_LINK    )\
	X("*",                link_broken,  MODE_BROK|MODE_LINK   )\
	X("~",                home_dir,     MODE_DIR              )

enum {
#define X(type, svg, tint) type,
	TYPES
	NTYPES
#undef  X
};

struct IconType icon_types[NTYPES] = {
#define X(n, s, t) [n] = { .name = #n, .svg = s, .tint = t },
	TYPES
#undef  X
};

struct IconPatt icon_patts[] = {
#define X(p, i, m) { .patt = p, .index = i, .mode = m },
	PATTERNS
#undef  X
};

size_t nicon_types = NTYPES;
size_t nicon_patts = LEN(icon_patts);

size_t icon_for_updir = up_dir;
size_t icon_for_dir   = dir;
size_t icon_for_file  = file;
